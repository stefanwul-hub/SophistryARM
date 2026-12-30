#include "../src/OriginalElasticFrames.h"

#include <array>
#include <cstdio>

namespace {
using namespace elastik_state;

template <class T>
bool read(T& value) { return std::fread(&value, sizeof(value), 1, stdin) == 1; }
template <class T>
bool write(T value) { return std::fwrite(&value, sizeof(value), 1, stdout) == 1; }
bool write_floats(const std::vector<float>& values) {
    return std::fwrite(values.data(), sizeof(float), values.size(), stdout) == values.size();
}
bool read_floats(std::vector<float>& values) {
    return std::fread(values.data(), sizeof(float), values.size(), stdin) == values.size();
}

bool validation() {
    ElasticSpectralFrames frames;
    std::array<float, 32> input{};
    input.fill(0.375f);
    int passed = !frames.analyze(input.data(), 4) + !frames.synthesize(input.data(), 32);
    if (!frames.initialize(16, 4, 4)) return false;
    const auto spectrum = frames.analyze(input.data(), 4);
    if (!spectrum || !frames.synthesize(spectrum->data(), spectrum->size())) return false;
    const auto window = frames.window();
    const auto norm = frames.normalization();
    const auto history = frames.input_history();
    const auto overlap = frames.overlap_history();
    for (const std::array<int, 3> shape : {std::array<int, 3>{0, 4, 4}, {15, 4, 4}, {65536, 4, 4},
                                          {16, 0, 4}, {16, 17, 4}, {16, 4, 0}, {16, 4, 17}}) {
        passed += !frames.initialize(shape[0], shape[1], shape[2]);
    }
    passed += !frames.analyze(nullptr, 4);
    passed += !frames.analyze(input.data(), 5);
    passed += !frames.synthesize(nullptr, 32);
    passed += !frames.synthesize(input.data(), 31);
    const bool preserved = window == frames.window() && norm == frames.normalization() &&
        history == frames.input_history() && overlap == frames.overlap_history();
    return write(passed) && write(static_cast<int>(preserved));
}

bool run(const int* header) {
    const int window = header[0], in_hop = header[1], out_hop = header[2], channels = header[3], blocks = header[4];
    if (!window) return validation();
    if (channels < 1 || channels > 4 || blocks < 1 || blocks > 32) return false;
    std::vector<ElasticSpectralFrames> frames(channels);
    for (auto& channel : frames) if (!channel.initialize(window, in_hop, out_hop)) return false;
    if (!write_floats(frames[0].window()) || !write_floats(frames[0].normalization())) return false;
    for (int block = 0; block < blocks; ++block) {
        int mode, reset;
        if (!read(mode) || !read(reset) || mode < 0 || mode > 1) return false;
        for (auto& channel : frames) {
            if (reset) channel.reset();
            std::vector<float> input(in_hop);
            if (!read_floats(input)) return false;
            const auto spectrum = channel.analyze(input.data(), input.size());
            if (!spectrum || !write_floats(*spectrum) || !write_floats(channel.input_history())) return false;
            std::vector<float> synthesis = *spectrum;
            if (mode && !read_floats(synthesis)) return false;
            const auto output = channel.synthesize(synthesis.data(), synthesis.size());
            if (!output || !write_floats(*output) || !write_floats(channel.overlap_history())) return false;
        }
    }
    return true;
}
} // namespace

int main() {
    for (;;) {
        int header[5];
        const auto count = std::fread(header, sizeof(int), 5, stdin);
        if (!count && std::feof(stdin)) return 0;
        if (count != 5 || !run(header) || std::fflush(stdout)) return 2;
    }
}
