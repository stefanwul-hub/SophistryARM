#include "OriginalProgramSampleRender.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace elastik_state {
namespace {

constexpr int block_frames = 512;
constexpr int input_capacity = 0x15fe0 / sizeof(float);

struct RenderedSample {
    ElastikOriginalFileOpenState open{};
    ElastikOriginalSampleFile file{};
    ElastikOriginalFileReader reader{};
    std::array<std::vector<float>, 2> pcm;

    static int frame_count(void* context) {
        return static_cast<int>(static_cast<RenderedSample*>(context)->pcm[0].size());
    }

    static bool read(void* context, float* const* output, int first, int count) {
        const auto& pcm = static_cast<RenderedSample*>(context)->pcm;
        if (first < 0 || count < 0 || static_cast<size_t>(first) > pcm[0].size() ||
            static_cast<size_t>(count) > pcm[0].size() - first) return false;
        if (!count) return true;
        for (unsigned channel = 0; channel < (static_cast<RenderedSample*>(context)->file.channel_format & 0xffu); ++channel) {
            if (output[channel]) std::copy_n(pcm[channel].data() + first, count, output[channel]);
        }
        return true;
    }

    static void lock(void*) {}

    explicit RenderedSample(const ElastikOriginalSampleFile& source) {
        reader.samples = {this, frame_count, read};
        file.channel_format = source.channel_format;
        file.sample_rate = source.sample_rate;
        file.sample_format = source.sample_format;
        file.reader = &reader.samples;
        file.lock = file.unlock = lock;
        open.file = &file;
        open.primary = &reader;
    }
};

// 0x1c47a8 subtracts a double-precision 0.01 from a float on each frame.
void append_block(RenderedSample& sample, float& gain, int expected, float* const* audio, int frames) {
    int first = 0;
    const int written = static_cast<int>(sample.pcm[0].size());
    if (gain == 0.0f && expected - 100 < static_cast<int64_t>(written) + frames) {
        gain = 1.0f;
        first = expected - written - 99;
    }
    for (int frame = first; frame < frames && gain > 0.0f; ++frame) {
        // A result shorter than 99 frames makes the i386 index negative.
        // Advance the ramp through that prefix without accessing memory
        // before the buffer. The samples in the valid range stay identical.
        if (frame >= 0) {
            audio[0][frame] *= gain;
            audio[1][frame] *= gain;
        }
        gain = static_cast<float>(static_cast<double>(gain) - 0.01);
    }
    for (int channel = 0; channel < 2; ++channel) {
        sample.pcm[channel].insert(sample.pcm[channel].end(), audio[channel], audio[channel] + frames);
    }
}

} // namespace

ProgramSampleRenderResult render_program_sample(const ElastikOriginalSampleFile& source,
    const ProgramSampleRenderPlan& plan, const ProgramSampleProcessor& processor) {
    if (!source.reader || (!source.known_frames && !source.reader->frame_count) || !source.lock || !source.unlock) return {SampleRenderStatus::SourceUnavailable, {}};
    if (!processor.set_ratios || !processor.required_frames || !processor.process || !processor.drain) {
        return {SampleRenderStatus::InvalidProcessor, {}};
    }
    const int frames = elastik_original_file_frame_count(&source);
    const float target = static_cast<float>(frames) * plan.stretch_ratio;
    const unsigned channels = source.channel_format & 0x100u ? source.channel_format & 0xffu : source.channel_format;
    if (frames < 0 || channels < 1 || channels > 2 || plan.kind == SampleTransformKind::Invalid ||
        !std::isfinite(plan.stretch_ratio) || plan.stretch_ratio <= 0.0f ||
        !std::isfinite(plan.pitch_ratio) || plan.pitch_ratio <= 0.0f ||
        !std::isfinite(source.sample_rate) || source.sample_rate <= 0.0 ||
        !(target >= 0.0f && target <= double(std::numeric_limits<int>::max()))) {
        return {SampleRenderStatus::InvalidInput, {}};
    }
    if (!processor.set_ratios(processor.context, plan.stretch_ratio, plan.pitch_ratio)) {
        return {SampleRenderStatus::ProcessorFailed, {}};
    }

    auto sample = std::make_shared<RenderedSample>(source);
    std::array<std::vector<float>, 2> input{std::vector<float>(input_capacity), std::vector<float>(input_capacity)};
    std::array<std::array<float, block_frames>, 2> output{};
    float* inputs[]{input[0].data(), input[1].data()};
    const float* const readonly_inputs[]{input[0].data(), input[1].data()};
    float* outputs[]{output[0].data(), output[1].data()};
    const int expected = static_cast<int>(target);
    int remaining = expected;
    int first = 0;
    float gain = 0.0f;
    bool more_input;
    do {
        const int required = processor.required_frames(processor.context);
        if (required < 0 || required > input_capacity) return {SampleRenderStatus::InvalidProcessor, {}};
        if (required) {
            for (auto& buffer : input) std::fill(buffer.begin(), buffer.end(), 0.0f);
        }
        const int available = std::min(required, frames - first);
        if (!elastik_original_read_file_channels(&source, inputs, first, available)) {
            return {SampleRenderStatus::ReadFailed, {}};
        }
        more_input = required < frames - first;
        first += available;
        // The final call receives the requested input count, including its
        // zero-padded suffix, as in the original worker.
        const int processed = processor.process(processor.context, readonly_inputs, required, outputs);
        if (processed < -1) {
            return {SampleRenderStatus::ProcessorFailed, {}};
        }
        if (required == 0 && more_input && processed == -1) return {SampleRenderStatus::Stalled, {}};
        const int count = std::min(remaining, block_frames);
        append_block(*sample, gain, expected, outputs, count);
        remaining -= count;

        while (remaining > 0) {
            const int next = processor.required_frames(processor.context);
            if (next < 0 || next > input_capacity) return {SampleRenderStatus::InvalidProcessor, {}};
            if (next) break;
            if (processor.process(processor.context, readonly_inputs, 0, outputs) < -1) {
                return {SampleRenderStatus::ProcessorFailed, {}};
            }
            const int count = std::min(remaining, block_frames);
            append_block(*sample, gain, expected, outputs, count);
            remaining -= count;
        }
    } while (more_input);

    while (remaining > 0) {
        const int result = processor.process(processor.context, nullptr, 0, outputs);
        if (result < -1) return {SampleRenderStatus::ProcessorFailed, {}};
        int count = block_frames;
        if (result == -1) {
            count = processor.drain(processor.context, outputs);
            if (count < 0 || count > block_frames) return {SampleRenderStatus::InvalidProcessor, {}};
        }
        count = std::min(remaining, count);
        append_block(*sample, gain, expected, outputs, count);
        remaining -= count;
        if (result == -1) break;
    }
    sample->file.known_frames = static_cast<int>(sample->pcm[0].size());
    OpenedSample opened(sample, &sample->open);
    return {SampleRenderStatus::Complete, std::move(opened), expected, gain};
}

} // namespace elastik_state
