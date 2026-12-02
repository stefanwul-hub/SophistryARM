#include "OriginalElasticFrames.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace elastik_state {

bool ElasticSpectralFrames::initialize(int window_frames, int input_hop, int output_hop) {
    if (window_frames < 16 || window_frames > 32768 || (window_frames & (window_frames - 1)) ||
        input_hop < 1 || input_hop > window_frames || output_hop < 1 || output_hop > window_frames / 2) return false;
    ElasticSpectralFrames updated;
    if (!updated.fft_.initialize(window_frames * 2)) return false;
    updated.window_frames_ = window_frames;
    updated.input_hop_ = input_hop;
    updated.output_hop_ = output_hop;
    updated.window_.resize(window_frames);
    updated.normalization_.resize(output_hop);
    updated.input_.resize(static_cast<std::size_t>(window_frames) * 2);
    updated.overlap_.resize(window_frames);
    const float step = 1.0f / static_cast<float>(window_frames - 1);
    for (int index = 0; index < window_frames; ++index) {
        const float argument = (static_cast<float>(index) * step) * 0x1.921fb6p+1f;
        updated.window_[index] = static_cast<float>(std::sin(static_cast<double>(argument)));
    }
    for (int index = 0; index < output_hop; ++index) {
        float sum = updated.window_[index] * updated.window_[index];
        for (int offset = output_hop; offset <= window_frames; offset += output_hop) {
            if (index <= window_frames - offset) {
                const float coefficient = updated.window_[(index + offset) % window_frames];
                sum = coefficient * coefficient + sum;
            }
        }
        updated.normalization_[index] = 1.0f / sum;
    }
    *this = std::move(updated);
    return true;
}

void ElasticSpectralFrames::reset() noexcept {
    std::fill(input_.begin(), input_.end(), 0.0f);
    std::fill(overlap_.begin(), overlap_.end(), 0.0f);
}

std::optional<std::vector<float>> ElasticSpectralFrames::analyze(const float* input, std::size_t frames) {
    if (!window_frames_ || !input || frames != static_cast<std::size_t>(input_hop_)) return std::nullopt;
    std::vector<float> spectrum(fft_.frames(), 0.0f);
    // Copy before shifting so callers may reuse the previous input window.
    std::memmove(input_.data() + (window_frames_ - input_hop_), input, frames * sizeof(float));
    const int half = window_frames_ / 2;
    const int fft_frames = fft_.frames();
    for (int index = 0; index < half; ++index) {
        spectrum[index] = input_[half + index] * window_[half + index];
        spectrum[fft_frames - half + index] = input_[index] * window_[index];
    }
    fft_.forward(spectrum.data(), spectrum.size());
    std::move(input_.begin() + input_hop_, input_.begin() + input_hop_ + window_frames_, input_.begin());
    return spectrum;
}

std::optional<std::vector<float>> ElasticSpectralFrames::synthesize(const float* spectrum, std::size_t values) {
    if (!window_frames_ || !spectrum || values != static_cast<std::size_t>(fft_.frames())) return std::nullopt;
    std::vector<float> time(spectrum, spectrum + values);
    std::vector<float> result(output_hop_);
    fft_.inverse(time.data(), time.size());
    const int half = window_frames_ / 2;
    const int fft_frames = fft_.frames();
    for (int index = 0; index < half; ++index) {
        overlap_[index] = (time[fft_frames - half + index] * window_[index]) * 0.5f + overlap_[index];
        overlap_[half + index] = (time[index] * window_[half + index]) * 0.5f + overlap_[half + index];
    }
    for (int index = 0; index < output_hop_; ++index) result[index] = overlap_[index] * normalization_[index];
    std::move(overlap_.begin() + output_hop_, overlap_.end(), overlap_.begin());
    std::fill(overlap_.end() - output_hop_, overlap_.end(), 0.0f);
    return result;
}

} // namespace elastik_state
