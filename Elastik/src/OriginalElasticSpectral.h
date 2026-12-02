#pragma once

#include "OriginalElasticFrames.h"

namespace elastik_state {

struct ElasticSpectralChannel {
    ElasticSpectralFrames frames;
    std::vector<float> previous_input_phase;
    std::vector<float> previous_output_phase;
    std::vector<float> analysis_spectrum;
};

struct ElasticSpectralState {
    int peak_count = 0;
    std::vector<int> assignment, peaks, scratch;
    std::vector<float> expected_phase, phase, advance, magnitude, coefficients;
    std::vector<float> rotation, cosine, sine, synthesis_phase;
    std::vector<float> recent_magnitude, older_magnitude;
    std::vector<float> inverse_energy, relative_difference;
    std::vector<float> reference_input_phase, reference_output_phase;
    std::vector<ElasticSpectralChannel> channels;
};

// Five stages of the classic core's portable FFT path, with its default
// spectral mode. Fixed hops; the outer streaming/resampling processor and
// optional harmonic mode are separate parts of the original engine.
class ElasticClassicSpectral {
public:
    // Power-of-two window 16..32768, channels 1..4, input hop 1..window,
    // output hop 1..window/2, output/input hop ratio 1/32..32.
    bool initialize(int window, int input_hop, int output_hop, int channels);
    // One planar input hop per channel. Finite PCM in [-32,32] is accepted.
    // Invalid input is rejected before changing any channel's state.
    std::optional<std::vector<std::vector<float>>> process(const std::vector<std::vector<float>>& input);
    const ElasticSpectralState& state() const noexcept { return state_; }

private:
    void analyze_phase(int channel);
    void select_peaks();
    void transient_coefficients();
    std::vector<float> synthesize_phase(int channel);
    int window_ = 0, input_hop_ = 0, output_hop_ = 0;
    float stretch_percent_ = 0.0f;
    ElasticSpectralState state_;
};

} // namespace elastik_state
