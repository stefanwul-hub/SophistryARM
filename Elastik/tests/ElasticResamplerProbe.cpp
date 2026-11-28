#include "../src/OriginalElasticResampler.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

namespace {
using namespace elastik_state;

template <class T>
bool read(T& value) { return std::fread(&value, sizeof(value), 1, stdin) == 1; }
template <class T>
bool write(T value) { return std::fwrite(&value, sizeof(value), 1, stdout) == 1; }

bool snapshot(const ElasticFloatResampler& resampler) {
    const auto& state = resampler.state();
    return write(state.phase_correction) && write(state.padding_frames) && write(state.input_offset) &&
        write(state.history_end) && write(state.output_frames) && write(state.coefficient_step) &&
        write(state.buffered_frames) && write(state.storage_shift) &&
        write(static_cast<int>(state.first_block)) && write(state.phase);
}

bool validate_inputs() {
    ElasticFloatResampler resampler;
    if (!write(static_cast<int>(resampler.process(nullptr, 0, 1.0f, 1.0f).status))) return false;
    if (!resampler.initialize(3, 128, 2) || !snapshot(resampler)) return false;
    if (!write(static_cast<int>(resampler.initialize(0, 128, 2))) ||
        !write(static_cast<int>(resampler.initialize(3, std::numeric_limits<int>::max(), 48)))) return false;
    std::array<float, 258> input{};
    for (const auto result : {
             resampler.process(nullptr, 1, 1.0f, 1.0f),
             resampler.process(input.data(), 129, 1.0f, 1.0f),
             resampler.process(input.data(), 1, 0.0f, 1.0f),
             resampler.process(input.data(), 1, std::numeric_limits<float>::quiet_NaN(), 1.0f),
             resampler.process(input.data(), 1, 10000.0f, 1.0f)}) {
        if (!write(static_cast<int>(result.status))) return false;
    }
    return write(static_cast<int>(resampler.input_frames_for(std::numeric_limits<int>::max(), 1.0f, 1.0f).has_value())) &&
        snapshot(resampler);
}

bool run(const int* header) {
    if (!header[0]) return validate_inputs();
    ElasticFloatResampler resampler;
    if (!resampler.initialize(header[0], header[1], header[2])) return false;
    if (!write(resampler.cutoff()) || !write(static_cast<int>(resampler.coefficients().size()))) return false;
    for (const auto* table : {&resampler.coefficients(), &resampler.coefficient_differences()}) {
        if (std::fwrite(table->data(), sizeof(float), table->size(), stdout) != table->size()) return false;
    }
    if (!snapshot(resampler)) return false;
    for (int block = 0; block < header[3]; ++block) {
        int command, frames, requested;
        float input_scale, output_scale;
        if (!read(command) || !read(frames) || !read(requested) || !read(input_scale) || !read(output_scale)) return false;
        std::vector<float> input(static_cast<size_t>(frames) * header[2]);
        if (!input.empty() && std::fread(input.data(), sizeof(float), input.size(), stdin) != input.size()) return false;
        if (command == 1) resampler.reset();
        const auto required = resampler.input_frames_for(requested, input_scale, output_scale);
        if (!required || !write(*required)) return false;
        ElasticResampleResult result{ElasticResampleStatus::Ready};
        if (command == 0) result = resampler.process(input.data(), frames, input_scale, output_scale);
        if (result.status != ElasticResampleStatus::Ready || !write(result.frames) || !snapshot(resampler)) return false;
        if (!result.interleaved.empty() &&
            std::fwrite(result.interleaved.data(), sizeof(float), result.interleaved.size(), stdout) != result.interleaved.size()) return false;
    }
    return true;
}
} // namespace

int main() {
    for (;;) {
        int header[4];
        const auto count = std::fread(header, sizeof(int), 4, stdin);
        if (!count && std::feof(stdin)) return 0;
        if (count != 4 || !run(header) || std::fflush(stdout)) return 2;
    }
}
