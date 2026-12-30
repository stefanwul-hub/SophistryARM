#include "../src/OriginalElasticStream.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <limits>

namespace {
using namespace elastik_state;
template<class T> bool write(T value) { return std::fwrite(&value, sizeof(value), 1, stdout) == 1; }
template<class T> bool values(const T* data, std::size_t count) { return std::fwrite(data, sizeof(T), count, stdout) == count; }
bool snapshot(const ElasticClassicStream& stream, int channels) {
    const auto& s = stream.state();
    const int counts[]{s.window, s.input_hop, s.output_hop, s.block_frames, s.available_input, s.output_position, s.tail_produced, s.stage};
    const float ratios[]{s.product, s.inverse_product, s.pitch, s.inverse_pitch};
    if (!values(counts, 8) || !values(ratios, 4)) return false;
    for (const auto& resampler : stream.resamplers()) {
        const auto& r = resampler.state();
        const int fields[]{r.phase_correction, r.padding_frames, r.input_offset, r.history_end, r.output_frames,
                           r.coefficient_step, r.buffered_frames, r.storage_shift, int(r.first_block)};
        if (!values(fields, 9) || !write(r.phase)) return false;
    }
    for (int channel = 0; channel < channels; ++channel) {
        if (!values(stream.input_storage()[channel].data(), s.available_input) ||
            !values(stream.output_storage()[channel].data() + stream.capacity(), std::max(s.output_position, 0))) return false;
    }
    const auto& core = stream.spectral().state();
    if (!write(core.peak_count)) return false;
    for (const auto* data : {&core.assignment, &core.peaks, &core.scratch}) if (!values(data->data(), data->size())) return false;
    for (const auto* data : {&core.expected_phase, &core.phase, &core.advance, &core.magnitude, &core.coefficients,
                            &core.rotation, &core.cosine, &core.sine, &core.synthesis_phase, &core.recent_magnitude,
                            &core.older_magnitude, &core.inverse_energy, &core.relative_difference,
                            &core.reference_input_phase, &core.reference_output_phase}) if (!values(data->data(), data->size())) return false;
    for (const auto& channel : core.channels) {
        for (const auto* data : {&channel.previous_input_phase, &channel.previous_output_phase, &channel.analysis_spectrum,
                                &channel.frames.input_history(), &channel.frames.overlap_history()}) if (!values(data->data(), data->size())) return false;
    }
    return true;
}
bool validate() {
    ElasticClassicStream stream;
    std::array<float, 512> left{}, right{};
    float* output[]{left.data(), right.data()};
    int passed = stream.required_frames() == -1;
    passed += stream.process(nullptr, 0, output) == -2;
    passed += stream.drain(output) == -1;
    if (!stream.initialize(512, 2, 44100.0f, 0, 1.2f, 1.0f)) return false;
    const int required = stream.required_frames();
    for (const auto shape : {std::array<float, 6>{0, 2, 44100, 0, 1, 1}, {512, 3, 44100, 0, 1, 1},
                            {512, 2, 0, 0, 1, 1}, {512, 2, 44100, 3, 1, 1}, {512, 2, 44100, 0, 1, 0.125f},
                            {512, 2, 44100, 0, 11, 1}, {512, 2, 44100, 0, 0.01f, 1},
                            {512, 2, std::numeric_limits<float>::infinity(), 0, 1, 1},
                            {512, 2, 44100, 0, std::numeric_limits<float>::quiet_NaN(), 1}}) {
        passed += !stream.initialize(int(shape[0]), int(shape[1]), shape[2], int(shape[3]), shape[4], shape[5]);
    }
    const float* input[]{left.data(), right.data()};
    passed += stream.process(nullptr, 1, output) == -2;
    passed += stream.process(input, -1, output) == -2;
    passed += stream.process(input, 1, nullptr) == -2;
    left[0] = 33.0f;
    passed += stream.process(input, 1, output) == -2;
    left[0] = std::numeric_limits<float>::infinity();
    passed += stream.process(input, 1, output) == -2;
    left[0] = std::numeric_limits<float>::quiet_NaN();
    passed += stream.process(input, 1, output) == -2;
    passed += required == stream.required_frames() && stream.state().available_input == 0;
    return write(passed) && write(19);
}
bool run() {
    int header[4]; float config[3]; int count;
    if (std::fread(header, sizeof(int), 4, stdin) != 4) return false;
    if (!header[0]) return validate();
    if (std::fread(config, sizeof(float), 3, stdin) != 3 || std::fread(&count, sizeof(int), 1, stdin) != 1 || count < 0 || count > 4096) return false;
    const int block = header[0], channels = header[1];
    ElasticClassicStream stream;
    const bool initialized = header[3] ? stream.initialize_preserving_stretch(block, channels, config[0], header[2], config[1], config[2]) :
                                        stream.initialize(block, channels, config[0], header[2], config[1], config[2]);
    if (!initialized || !write(header[3] ? stream.state().pitch : stream.adjusted_stretch()) || !snapshot(stream, channels)) return false;
    for (int command = 0; command < count; ++command) {
        int action, frames;
        if (std::fread(&action, sizeof(int), 1, stdin) != 1 || std::fread(&frames, sizeof(int), 1, stdin) != 1 || frames < 0 || frames > stream.capacity()) return false;
        std::vector<std::vector<float>> input(channels, std::vector<float>(frames));
        std::vector<std::vector<float>> output(channels, std::vector<float>(block, 0.125f));
        std::array<const float*, 2> inputs{}; std::array<float*, 2> outputs{};
        for (int channel = 0; channel < channels; ++channel) {
            if (std::fread(input[channel].data(), sizeof(float), frames, stdin) != std::size_t(frames)) return false;
            inputs[channel] = input[channel].data(); outputs[channel] = output[channel].data();
        }
        const auto before = input;
        if (!write(stream.required_frames())) return false;
        const int result = action == 2 ? stream.drain(outputs.data()) : stream.process(action == 1 ? nullptr : inputs.data(), frames, outputs.data());
        if (input != before || !write(result) || !snapshot(stream, channels)) return false;
        for (const auto& data : output) if (!values(data.data(), data.size())) return false;
    }
    return true;
}
}
int main() { return run() && std::fflush(stdout) == 0 ? 0 : 2; }
