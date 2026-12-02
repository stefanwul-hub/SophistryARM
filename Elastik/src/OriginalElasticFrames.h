#pragma once

#include "OriginalElasticFft.h"

#include <optional>

namespace elastik_state {

// Per-channel analysis and synthesis surrounding the classic core's spectral
// processing. The caller supplies the synthesis spectrum. These stages alone
// do not calculate an elastic phase trajectory or implement a time stretch.
class ElasticSpectralFrames {
public:
    // The original classic core uses twice the window size for the real FFT.
    // This interface accepts windows 16..32768, input hops 1..window and
    // output hops 1..window/2. Rejected configurations preserve existing state.
    bool initialize(int window_frames, int input_hop, int output_hop);
    void reset() noexcept;
    std::optional<std::vector<float>> analyze(const float* input, std::size_t frames);
    std::optional<std::vector<float>> synthesize(const float* spectrum, std::size_t values);

    const std::vector<float>& window() const noexcept { return window_; }
    const std::vector<float>& normalization() const noexcept { return normalization_; }
    const std::vector<float>& input_history() const noexcept { return input_; }
    const std::vector<float>& overlap_history() const noexcept { return overlap_; }

private:
    ElasticRealFft fft_;
    int window_frames_ = 0;
    int input_hop_ = 0;
    int output_hop_ = 0;
    std::vector<float> window_;
    std::vector<float> normalization_;
    std::vector<float> input_;
    std::vector<float> overlap_;
};

} // namespace elastik_state
