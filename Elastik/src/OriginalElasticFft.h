#pragma once

#include <cstddef>
#include <vector>

namespace elastik_state {

// Real Fourier pair used by the classic elastic core's portable CPU path.
// The packed spectrum is [Re(0)..Re(N/2), Im(N/2-1)..Im(1)]. The original
// forward gain is 2/N; an unmodified forward/inverse pair returns 2*input.
class ElasticRealFft {
public:
    // Powers of two through the largest FFT used by the original classic core.
    // A rejected initialization preserves the previous plan.
    bool initialize(int frames);
    bool forward(float* samples, std::size_t count) const noexcept;
    bool inverse(float* spectrum, std::size_t count) const noexcept;

    int frames() const noexcept { return frames_; }
    const std::vector<float>& sine_table() const noexcept { return sine_; }
    const std::vector<float>& cosine_table() const noexcept { return cosine_; }

private:
    int frames_ = 0;
    std::vector<float> sine_;
    std::vector<float> cosine_;
};

} // namespace elastik_state
