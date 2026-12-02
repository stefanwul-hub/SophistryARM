#include "../src/OriginalElasticSpectral.h"

#include <array>
#include <cstdio>
#include <limits>

namespace {
using namespace elastik_state;
template <class T> bool write(T value) { return std::fwrite(&value, sizeof(value), 1, stdout) == 1; }
template <class T> bool write_vector(const std::vector<T>& data) {
    return std::fwrite(data.data(), sizeof(T), data.size(), stdout) == data.size();
}
std::vector<unsigned char> serialized(const ElasticClassicSpectral& core) {
    std::vector<unsigned char> bytes;
    const auto append = [&](const auto* data, std::size_t count) {
        const auto* begin = reinterpret_cast<const unsigned char*>(data);
        bytes.insert(bytes.end(), begin, begin + count * sizeof(*data));
    };
    const auto& state = core.state();
    append(&state.peak_count, 1);
    for (const auto* data : {&state.assignment, &state.peaks, &state.scratch}) append(data->data(), data->size());
    for (const auto* data : {&state.expected_phase, &state.phase, &state.advance, &state.magnitude, &state.coefficients,
                            &state.rotation, &state.cosine, &state.sine, &state.synthesis_phase,
                            &state.recent_magnitude, &state.older_magnitude, &state.inverse_energy, &state.relative_difference,
                            &state.reference_input_phase, &state.reference_output_phase}) append(data->data(), data->size());
    for (const auto& channel : state.channels) {
        for (const auto* data : {&channel.previous_input_phase, &channel.previous_output_phase, &channel.analysis_spectrum,
                                &channel.frames.input_history(), &channel.frames.overlap_history()}) append(data->data(), data->size());
    }
    return bytes;
}
bool snapshot(const ElasticClassicSpectral& core) { return write_vector(serialized(core)); }
bool validation() {
    ElasticClassicSpectral core;
    int passed = !core.process({});
    if (!core.initialize(16, 4, 8, 2)) return false;
    std::vector<std::vector<float>> input(2, std::vector<float>(4, 0.375f));
    if (!core.process(input)) return false;
    const auto before = serialized(core);
    for (const std::array<int, 4> shape : {std::array<int, 4>{0, 4, 8, 2}, {15, 4, 8, 2}, {16, 0, 8, 2},
                                          {16, 4, 0, 2}, {16, 4, 8, 5}, {128, 1, 64, 2}, {128, 128, 1, 2}}) {
        passed += !core.initialize(shape[0], shape[1], shape[2], shape[3]);
    }
    auto invalid = input;
    invalid.pop_back();
    passed += !core.process(invalid);
    invalid = input;
    invalid[1].pop_back();
    passed += !core.process(invalid);
    for (float value : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 33.0f}) {
        invalid = input;
        invalid[1][3] = value;
        passed += !core.process(invalid);
    }
    const bool preserved = before == serialized(core);
    input = {{-32.0f, 32.0f, 0.0f, -0.0f}, {32.0f, -32.0f, 0.0f, -0.0f}};
    const auto result = core.process(input);
    if (!write(passed) || !write(static_cast<int>(preserved)) || !write(static_cast<int>(result.has_value())) || !result ||
        !snapshot(core)) return false;
    for (const auto& channel : *result) if (!write_vector(channel)) return false;
    return true;
}
bool run(const int* header) {
    const int window = header[0], in_hop = header[1], out_hop = header[2], channels = header[3], blocks = header[4];
    if (!window) return validation();
    ElasticClassicSpectral core;
    if (!core.initialize(window, in_hop, out_hop, channels) || blocks < 1 || blocks > 32 || !snapshot(core)) return false;
    for (int block = 0; block < blocks; ++block) {
        int restart;
        if (std::fread(&restart, sizeof(int), 1, stdin) != 1) return false;
        if (restart && !core.initialize(window, in_hop, out_hop, channels)) return false;
        std::vector<std::vector<float>> input(channels, std::vector<float>(in_hop));
        for (auto& channel : input) if (std::fread(channel.data(), sizeof(float), channel.size(), stdin) != channel.size()) return false;
        const auto output = core.process(input);
        if (!output || !snapshot(core)) return false;
        for (const auto& channel : *output) if (!write_vector(channel)) return false;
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
