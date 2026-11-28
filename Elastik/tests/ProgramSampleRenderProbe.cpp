#include "../src/OriginalProgramSampleRender.h"
#include "../src/OriginalProgramVoice.h"

#include <array>
#include <cstdio>
#include <cstring>

namespace {
using namespace elastik_state;

struct Fixture {
    int channels;
    int profile;
    int flush_blocks;
    int tail;
    int frames;
    int calls = 0;
    int flushed = 0;
    bool fail_read = false;
    std::vector<uint32_t> trace;

    void event(uint32_t op, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0) {
        trace.insert(trace.end(), {op, a, b, c});
    }
};

uint32_t bits(float value) {
    uint32_t word;
    std::memcpy(&word, &value, sizeof(word));
    return word;
}
int frame_count(void* p) { return static_cast<Fixture*>(p)->frames; }
void lock(void*) {}

bool read_source(void* p, float* const* outputs, int first, int count) {
    auto& f = *static_cast<Fixture*>(p);
    f.event(5, first, count);
    if (f.fail_read && (f.profile == 14 || first > 0)) return false;
    for (int channel = 0; channel < f.channels; ++channel) {
        for (int i = 0; i < count; ++i) {
            const int value = ((first + i) * 73 + channel * 1009) % 32768 - 16384;
            outputs[channel][i] = static_cast<float>(value) / 32768.0f;
        }
    }
    return true;
}

bool set_ratios(void* p, float stretch, float pitch) {
    auto& f = *static_cast<Fixture*>(p);
    f.event(1, bits(stretch), bits(pitch));
    return f.profile != 8;
}

int required_frames(void* p) {
    auto& f = *static_cast<Fixture*>(p);
    constexpr int requests[]{64, 513, 0, 22520, 225, 0, 19, 512};
    constexpr int varying[]{0, 7, 0, 0, 1024, 0, 3, 0};
    constexpr int bursts[]{0, 0, 37, 0, 0, 97};
    int count = f.profile < 8 ? requests[f.profile] : 64;
    if (f.profile == 2) count = varying[f.calls % 8];
    if (f.profile == 5) count = bursts[f.calls % 6];
    if (f.profile == 9) count = 22521;
    if (f.profile == 10) count = 0;
    if (f.profile == 12 || f.profile == 13) count = 513;
    f.event(2, count);
    return count;
}

void generate(float* const* outputs, int seed, uint32_t signature) {
    for (int channel = 0; channel < 2; ++channel) {
        for (int i = 0; i < 512; ++i) {
            const int value = (i * 73 + channel * 1009 + seed * 137 + (signature & 0xffff)) % 32768 - 16384;
            outputs[channel][i] = static_cast<float>(value) / 32768.0f;
        }
    }
}

int process(void* p, const float* const* inputs, int frames, float* const* outputs) {
    auto& f = *static_cast<Fixture*>(p);
    uint32_t signature = 2166136261u;
    if (inputs) {
        for (int channel = 0; channel < 2; ++channel) {
            for (int i = 0; i < frames; ++i) signature = (signature ^ bits(inputs[channel][i])) * 16777619u;
        }
    }
    f.event(3, inputs != nullptr, frames, signature);
    generate(outputs, ++f.calls, signature);
    if (f.profile == 10) return -1;
    if (f.profile == 16 && f.calls >= 3) return -2;
    if (f.profile == 11 || (!inputs && f.profile == 12)) return -2;
    if (!inputs && f.flushed++ >= f.flush_blocks) return -1;
    return 0;
}

int drain(void* p, float* const* outputs) {
    auto& f = *static_cast<Fixture*>(p);
    f.event(4, f.tail);
    generate(outputs, f.calls + 100, 0);
    return f.profile == 13 ? 513 : f.tail;
}

template <class T>
bool write(T value) { return std::fwrite(&value, sizeof(value), 1, stdout) == 1; }

bool playback(const ElastikOriginalSampleFile& file) {
    ProgramMapping mapping{};
    mapping.mix.volume = 1.0f;
    mapping.loop.stop_degree = 360.0f;
    ProgramVoicePlayback voice{};
    if (!trigger_program_voice(voice, mapping, file, 2, 36, 95, 0)) return false;
    ElastikOriginalSampleHandle handle{&file, nullptr, true};
    for (int frames : {31, 97, 129}) {
        std::array<std::vector<float>, 2> audio{std::vector<float>(frames + 8, 0.125f), std::vector<float>(frames + 8, 0.125f)};
        float* buffers[]{audio[0].data() + 4, audio[1].data() + 4};
        const auto result = render_program_voice(voice, mapping, handle, buffers, 2, frames);
        if (!write(result.status) || !write(voice.loop.cursor)) return false;
        for (const auto& channel : audio) {
            if (!channel.empty() &&
            std::fwrite(channel.data(), sizeof(float), channel.size(), stdout) != channel.size()) return false;
        }
    }
    return true;
}

bool run(const int* header) {
    std::string raw(header[0], '\0');
    if (std::fread(raw.data(), 1, raw.size(), stdin) != raw.size()) return false;
    const auto decoded = decode_program_state(raw);
    if (!decoded.program || decoded.program->mappings.size() != 1) return false;
    const auto& state = *decoded.program;
    const auto& mapping = state.mappings.front();
    const auto plan = plan_program_sample(mapping, state.tempo, state.algorithm, u"abc120source.WAV", 44100, header[1]);
    Fixture fixture{header[2], header[3], header[4], header[5], header[1]};
    fixture.fail_read = header[3] == 14 || header[3] == 15;
    const ElastikOriginalSampleReader reader{&fixture, frame_count, read_source};
    ElastikOriginalSampleFile file{};
    file.known_frames = header[1];
    file.channel_format = fixture.channels;
    file.sample_rate = 44100;
    file.reader = &reader;
    file.lock = file.unlock = lock;
    const ProgramSampleProcessor processor{&fixture, set_ratios, required_frames, process, drain};
    const auto result = render_program_sample(file, plan, processor);
    const int actual = result.sample ? elastik_original_file_frame_count(result.sample->file) : 0;
    if (!write(result.status) || !write(result.expected_frames) || !write(actual) || !write(result.tail_gain) ||
        !write(static_cast<uint32_t>(fixture.trace.size()))) return false;
    if (std::fwrite(fixture.trace.data(), sizeof(uint32_t), fixture.trace.size(), stdout) != fixture.trace.size()) return false;
    if (!result.sample) return true;
    if (result.sample->file->channel_format != file.channel_format || result.sample->file->sample_rate != file.sample_rate) return false;
    std::array<std::vector<float>, 2> audio{std::vector<float>(actual), std::vector<float>(actual)};
    float* outputs[]{audio[0].data(), audio[1].data()};
    if (!result.sample->file->reader->read(result.sample->file->reader->context, outputs, 0, actual)) return false;
    for (const auto& channel : audio) {
        if (!channel.empty() &&
            std::fwrite(channel.data(), sizeof(float), channel.size(), stdout) != channel.size()) return false;
    }
    return actual <= 1 || fixture.channels == 1 || playback(*result.sample->file);
}
} // namespace

int main() {
    for (;;) {
        int header[6];
        const auto count = std::fread(header, sizeof(int), 6, stdin);
        if (!count && std::feof(stdin)) return 0;
        if (count != 6 || !run(header) || std::fflush(stdout)) return 2;
    }
}
