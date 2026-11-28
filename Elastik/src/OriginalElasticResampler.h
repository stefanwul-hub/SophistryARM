#pragma once

#include <optional>
#include <vector>

namespace elastik_state {

struct ElasticResamplerState {
    int phase_correction = 0;
    int padding_frames = 0;
    int input_offset = 0;
    int history_end = 0;
    int output_frames = 0;
    int coefficient_step = 0;
    int buffered_frames = 0;
    int storage_shift = 0;
    bool first_block = true;
    double phase = 0.0;
};

enum class ElasticResampleStatus { Ready, Uninitialized, InvalidInput, CapacityExceeded };

struct ElasticResampleResult {
    ElasticResampleStatus status;
    int frames = 0;
    std::vector<float> interleaved{};
};

// Float resampler used inside the original elastic processors. Samples are
// interleaved. One instance retains its filter history between successive calls.
class ElasticFloatResampler {
public:
    // Original factory accepts quality 1..120. The capacity and channel count
    // define the input storage used by the original constructor.
    bool initialize(int quality, int input_capacity, int channels);
    void reset() noexcept;
    std::optional<int> input_frames_for(int output_frames, float numerator, float denominator) const noexcept;
    ElasticResampleResult process(const float* input, int frames, float input_scale, float output_scale);

    const ElasticResamplerState& state() const noexcept { return state_; }
    const std::vector<float>& coefficients() const noexcept { return coefficients_; }
    const std::vector<float>& coefficient_differences() const noexcept { return differences_; }
    float cutoff() const noexcept { return cutoff_; }

private:
    float interpolate(int index) const noexcept;
    float sample_at(int channel, double phase, int coefficient_step, float gain) const noexcept;

    ElasticResamplerState state_;
    std::vector<float> coefficients_;
    std::vector<float> differences_;
    std::vector<float> history_;
    int capacity_ = 0;
    int channels_ = 0;
    int radius_ = 0;
    int prefix_ = 0;
    float cutoff_ = 0.0f;
};

} // namespace elastik_state
