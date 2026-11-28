#include "OriginalElasticResampler.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace elastik_state {
namespace {

constexpr float pi = 3.1415927410125732421875f;

float bessel_i0(float x) noexcept {
    float sum = 1.0f;
    float term = 1.0f;
    int order = 1;
    do {
        const float normalized = (x * 0.5f) / static_cast<float>(order++);
        term *= normalized * normalized;
        sum += term;
    } while (static_cast<double>(term) >= static_cast<double>(sum) * 1.0e-21);
    return sum;
}

float window(float index, int count, float denominator) noexcept {
    const float position = index / static_cast<float>(count - 1);
    const float argument = std::sqrt(1.0f - position * position) * 9.0f;
    return bessel_i0(argument) * denominator;
}

bool fits_int(double value) noexcept {
    return value >= 0.0 && value <= std::numeric_limits<int>::max();
}

int output_count(float ratio, float inverse, int frames) noexcept {
    int count = 0;
    if (ratio < 1.0f) {
        while (std::floor((static_cast<float>(count) * inverse) * 100.0f + 0.5f) <
               static_cast<double>(frames) * 100.0) ++count;
    } else {
        const float limit = std::floor((ratio * static_cast<float>(frames)) * 100.0f + 0.5f);
        while (static_cast<double>(count) * 100.0 < limit) ++count;
    }
    return count;
}

} // namespace

bool ElasticFloatResampler::initialize(int quality, int input_capacity, int channels) {
    if (quality < 1 || quality > 120 || input_capacity < 0 || channels < 1 || channels > 48) return false;
    const int radius = quality + 1;
    const int64_t prefix = static_cast<int64_t>(radius * 1000 + 1) * channels;
    const int64_t storage = prefix * 2 + (static_cast<int64_t>(radius) * 2 + input_capacity) * channels;
    if (storage > std::numeric_limits<int>::max()) return false;

    ElasticFloatResampler updated;
    updated.capacity_ = input_capacity;
    updated.channels_ = channels;
    updated.radius_ = radius;
    updated.prefix_ = static_cast<int>(prefix);
    updated.cutoff_ = static_cast<float>(quality) * 0.00078125f + 0.9f;
    const int count = quality * 256;
    updated.coefficients_.resize(count);
    updated.differences_.resize(count);
    updated.history_.resize(static_cast<size_t>(storage));
    updated.coefficients_[0] = updated.cutoff_;
    const float denominator = 1.0f / bessel_i0(9.0f);
    for (int index = 1; index < count; ++index) {
        const float x = static_cast<float>(index) / 256.0f;
        const float argument = (x * updated.cutoff_) * pi;
        const float sinc = static_cast<float>(std::sin(static_cast<double>(argument)) /
                                              static_cast<double>(x * pi));
        updated.coefficients_[index] = sinc * window(static_cast<float>(index), count, denominator);
        updated.differences_[index - 1] = updated.coefficients_[index] - updated.coefficients_[index - 1];
    }
    updated.reset();
    *this = std::move(updated);
    return true;
}

void ElasticFloatResampler::reset() noexcept {
    std::fill(history_.begin(), history_.end(), 0.0f);
    state_ = {};
    state_.padding_frames = radius_ * 2;
    state_.input_offset = state_.padding_frames;
    state_.history_end = state_.padding_frames;
    state_.phase = state_.padding_frames;
}

std::optional<int> ElasticFloatResampler::input_frames_for(int output_frames, float numerator,
                                                         float denominator) const noexcept {
    if (coefficients_.empty() || output_frames < 0 || !std::isfinite(numerator) || !std::isfinite(denominator) ||
        numerator <= 0.0f || denominator <= 0.0f) return std::nullopt;
    const float ratio = (1.0f / denominator) * numerator;
    const float scaled = static_cast<float>(output_frames) * ratio;
    double frames;
    if (state_.first_block) {
        const double padding = std::max(static_cast<double>(state_.padding_frames),
                                       static_cast<double>(std::max(1.0f, ratio)) * radius_ + 1.0);
        frames = std::ceil(padding + scaled);
    } else {
        frames = std::ceil(scaled - static_cast<float>(state_.buffered_frames));
    }
    if (!std::isfinite(frames) || frames < std::numeric_limits<int>::min() ||
        frames > std::numeric_limits<int>::max()) return std::nullopt;
    return static_cast<int>(frames);
}

float ElasticFloatResampler::interpolate(int index) const noexcept {
    const int tap = index >> 7;
    const float fraction = static_cast<float>(index & 0x7f);
    return (fraction * differences_[tap]) * 0.0078125f + coefficients_[tap];
}

float ElasticFloatResampler::sample_at(int channel, double phase, int step, float gain) const noexcept {
    const int fixed = static_cast<int>(phase * 32768.0);
    const int center = fixed >> 15;
    const int base = prefix_ - state_.storage_shift + center * channels_ + channel;
    const int phase_left = fixed & 0x7fff;
    int coefficient = (step * phase_left) >> 15;
    int offset = base;
    float left = 0.0f;
    const int count = static_cast<int>(coefficients_.size());
    while (coefficient < count * 128) {
        left += interpolate(coefficient) * history_[offset];
        offset -= channels_;
        coefficient += step;
    }
    const int phase_right = -fixed & 0x7fff;
    coefficient = (step * phase_right) >> 15;
    if (!phase_right) coefficient += step;
    offset = base + channels_;
    float right = 0.0f;
    while (coefficient < (count - 1) * 128) {
        right += interpolate(coefficient) * history_[offset];
        offset += channels_;
        coefficient += step;
    }
    return (right + left) * gain;
}

ElasticResampleResult ElasticFloatResampler::process(const float* input, int frames, float input_scale,
                                                    float output_scale) {
    if (coefficients_.empty()) return {ElasticResampleStatus::Uninitialized};
    if (frames < 0 || (frames && !input) || !std::isfinite(input_scale) || !std::isfinite(output_scale) ||
        input_scale <= 0.0f || output_scale <= 0.0f) return {ElasticResampleStatus::InvalidInput};
    if (frames > capacity_) return {ElasticResampleStatus::CapacityExceeded};
    const float ratio = (1.0f / input_scale) * output_scale;
    const float inverse = 1.0f / ratio;
    const float padding = std::max(static_cast<float>(state_.padding_frames),
                                  static_cast<float>(radius_) * std::max(1.0f, inverse) + 1.0f);
    const double scaled_step = static_cast<double>(std::min(ratio * 256.0f, 256.0f) * 128.0f) + 0.5;
    if (!fits_int(padding) || !(scaled_step >= 1.0) || !std::isfinite(ratio) || !std::isfinite(inverse)) {
        return {ElasticResampleStatus::InvalidInput};
    }

    auto next = state_;
    const int growth = static_cast<int>(padding) - next.padding_frames;
    if (growth > (prefix_ - state_.storage_shift) / channels_) {
        return {ElasticResampleStatus::CapacityExceeded};
    }
    next.padding_frames += growth;
    next.input_offset += growth;
    next.history_end += growth;
    next.phase += growth;
    const int64_t shifted = static_cast<int64_t>(next.storage_shift) + static_cast<int64_t>(growth) * channels_;
    const int64_t base = prefix_ - shifted;
    const int64_t write = base + static_cast<int64_t>(next.input_offset + next.buffered_frames) * channels_;
    if (base < 0 || write < 0 || write + static_cast<int64_t>(frames) * channels_ > static_cast<int64_t>(history_.size())) {
        return {ElasticResampleStatus::CapacityExceeded};
    }
    next.storage_shift = static_cast<int>(shifted);
    const int span = next.buffered_frames + frames - (next.first_block ? next.padding_frames : 0);
    const double maximum = static_cast<double>(std::max(span, 0)) * ratio + 2.0;
    if (!fits_int(maximum) || maximum * channels_ > std::numeric_limits<int>::max()) {
        return {ElasticResampleStatus::CapacityExceeded};
    }
    const int count = output_count(ratio, inverse, span);
    double end_phase = next.phase;
    for (int frame = 0; frame < count; ++frame) {
        if (!fits_int(end_phase * 32768.0)) return {ElasticResampleStatus::CapacityExceeded};
        end_phase += static_cast<double>(inverse);
    }
    ElasticResampleResult result{ElasticResampleStatus::Ready, count, std::vector<float>(static_cast<size_t>(count) * channels_)};

    if (frames) std::copy_n(input, static_cast<size_t>(frames) * channels_, history_.data() + write);
    state_ = next;
    state_.coefficient_step = static_cast<int>(scaled_step);
    const float gain = ratio < 1.0f ? ratio * 0.99f : 0.99f;
    const double start = state_.phase;
    for (int channel = 0; channel < channels_; ++channel) {
        double phase = start;
        for (int frame = 0; frame < count; ++frame) {
            result.interleaved[static_cast<size_t>(frame) * channels_ + channel] =
                sample_at(channel, phase, state_.coefficient_step, gain);
            phase += static_cast<double>(inverse);
        }
    }
    state_.phase = end_phase;

    state_.first_block = false;
    state_.buffered_frames += frames + state_.input_offset;
    state_.output_frames = count;
    state_.buffered_frames -= span + state_.padding_frames * 2;
    state_.phase -= span;
    state_.history_end += span;
    state_.phase_correction = static_cast<int>(state_.phase - state_.padding_frames);
    state_.phase -= state_.phase_correction;
    state_.history_end += state_.phase_correction;
    state_.input_offset = span + state_.padding_frames * 3 - state_.history_end;

    const int move = (state_.history_end - state_.padding_frames) * channels_;
    const int begin = -state_.padding_frames * channels_;
    const int end = (state_.input_offset + state_.buffered_frames) * channels_;
    for (int offset = begin; offset < end; ++offset) {
        history_[base + offset] = history_[base + offset + move];
    }
    state_.history_end = state_.padding_frames;
    return result;
}

} // namespace elastik_state
