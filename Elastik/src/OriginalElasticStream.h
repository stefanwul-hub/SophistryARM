#pragma once

#include "OriginalElasticResampler.h"
#include "OriginalElasticSpectral.h"

namespace elastik_state {

struct ElasticStreamState {
    int window = 0, input_hop = 0, output_hop = 0;
    int block_frames = 0, available_input = 0, output_position = 0, tail_produced = 0;
    int stage = 0;
    float product = 0.0f, inverse_product = 0.0f, pitch = 0.0f, inverse_pitch = 0.0f;
};

// Classic portable processor 0x2910a0. Fixed ratios, mono or stereo, default
// spectral mode and the original mid/side stereo path. Owns both the spectral
// core and one quality-3 float resampler per channel.
class ElasticClassicStream {
public:
    // Quality modes 0..2; finite sample rate > 0; blocks 1..4096.
    // Pitch 1/4..4 and stretch*pitch 0.1..10. Reinitializing resets the stream.
    // Invalid initialization preserves the previous stream.
    bool initialize(int block_frames, int channels, float sample_rate, int quality_mode,
                    float stretch, float pitch);
    // Alternate original setter 0x290906: quantize the pitch rather than the
    // duration. Used by the offline factory interface's virtual slot 0x18.
    bool initialize_preserving_stretch(int block_frames, int channels, float sample_rate, int quality_mode,
                                      float stretch, float pitch);
    float adjusted_stretch() const noexcept { return state_.product * state_.inverse_pitch; }
    int required_frames() const noexcept;
    // 0: a complete block was written; -1: not ready/EOF; -2: invalid input.
    // A null input with zero frames advances the original final zero padding.
    // Non-null input with zero frames only consumes pending output.
    // Input PCM must be finite in [-32,32]. Caller input is preserved.
    int process(const float* const* input, int frames, float* const* output);
    // Writes the final 0..block_frames-1 samples, or returns -1 if unavailable.
    int drain(float* const* output);

    const ElasticStreamState& state() const noexcept { return state_; }
    const std::vector<std::vector<float>>& input_storage() const noexcept { return input_; }
    const std::vector<std::vector<float>>& output_storage() const noexcept { return output_; }
    const std::vector<ElasticFloatResampler>& resamplers() const noexcept { return resamplers_; }
    const ElasticClassicSpectral& spectral() const noexcept { return core_; }
    int capacity() const noexcept { return capacity_; }

private:
    bool initialize_with_policy(int block_frames, int channels, float sample_rate, int quality_mode,
                                float stretch, float pitch, bool preserve_stretch);
    bool append(const float* const* input, int frames);
    bool step();
    void emit(float* const* output, int frames);
    bool valid_output(float* const* output) const noexcept;
    int channels_ = 0, capacity_ = 0;
    ElasticStreamState state_;
    ElasticClassicSpectral core_;
    std::vector<ElasticFloatResampler> resamplers_;
    std::vector<std::vector<float>> input_, output_;
};

} // namespace elastik_state
