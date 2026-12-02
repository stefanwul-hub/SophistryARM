#include "OriginalElasticSpectral.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace elastik_state {
namespace {
constexpr float pi = 0x1.921fb6p+1f;
constexpr float two_pi = 0x1.921fb6p+2f;
constexpr float negative_inverse_two_pi = -0x1.45f306p-3f;

float remainder_phase(float shifted) noexcept {
    const float revolutions = std::floor(shifted * negative_inverse_two_pi);
    return static_cast<float>(static_cast<double>(revolutions) * static_cast<double>(two_pi) +
                              static_cast<double>(shifted));
}
float advance_phase(float phase, float previous, float expected) noexcept {
    const float shifted = ((phase - previous) - expected) + pi;
    return expected + (remainder_phase(shifted) + pi);
}
float wrapped_phase(float phase) noexcept { return remainder_phase(phase + pi) + pi; }
float angle(float imaginary, float real) noexcept {
    if (real == 0.0f && imaginary != 0.0f) return 0x1.921fb6p+0f;
    return static_cast<float>(std::atan2(static_cast<double>(imaginary), static_cast<double>(real)));
}
} // namespace

bool ElasticClassicSpectral::initialize(int window, int input_hop, int output_hop, int channels) {
    if (window < 16 || window > 32768 || (window & (window - 1)) || input_hop < 1 || input_hop > window ||
        output_hop < 1 || output_hop > window / 2 || channels < 1 || channels > 4) return false;
    const float ratio = static_cast<float>(output_hop) / static_cast<float>(input_hop);
    if (ratio < 0.03125f || ratio > 32.0f) return false;
    ElasticClassicSpectral updated;
    updated.window_ = window;
    updated.input_hop_ = input_hop;
    updated.output_hop_ = output_hop;
    updated.stretch_percent_ = 100.0f * ratio;
    auto& state = updated.state_;
    state.assignment.resize(window);
    state.peaks.resize(window);
    state.scratch.resize(window);
    state.expected_phase.resize(window * 2);
    const float step = (static_cast<float>(input_hop) * two_pi) / static_cast<float>(window * 2);
    for (int index = 0; index < window * 2; ++index) state.expected_phase[index] = static_cast<float>(index) * step;
    state.phase.resize(window + 1);
    state.advance.resize(window);
    state.magnitude.resize(window + 1);
    state.coefficients.resize(window);
    state.rotation.resize(window);
    state.cosine.resize(window);
    state.sine.resize(window);
    state.synthesis_phase.resize(window + 1);
    state.recent_magnitude.resize(window * 2);
    state.older_magnitude.resize(window * 2);
    state.inverse_energy.resize(window * 2);
    state.relative_difference.resize(window);
    state.reference_input_phase.resize(window);
    state.reference_output_phase.resize(window);
    state.channels.resize(channels);
    for (auto& channel : state.channels) {
        if (!channel.frames.initialize(window, input_hop, output_hop)) return false;
        channel.previous_input_phase.resize(window);
        channel.previous_output_phase.resize(window);
        channel.analysis_spectrum.resize(window * 2);
    }
    *this = std::move(updated);
    return true;
}

void ElasticClassicSpectral::analyze_phase(int channel_index) {
    auto& state = state_;
    auto& channel = state.channels[channel_index];
    const auto& spectrum = channel.analysis_spectrum;
    state.phase[0] = spectrum[0] < 0.0f ? pi : 0.0f;
    state.phase[window_] = spectrum[window_] < 0.0f ? pi : 0.0f;
    for (int index = 1; index < window_; ++index) {
        const float phase = angle(spectrum[window_ * 2 - index], spectrum[index]);
        state.phase[index] = phase;
        state.advance[index] = advance_phase(phase, channel.previous_input_phase[index], state.expected_phase[index]);
    }
    state.magnitude[0] = std::fabs(spectrum[0]) * 0.5f;
    state.magnitude[window_] = std::fabs(spectrum[window_]) * 0.5f;
    if (channel_index == 0) {
        std::copy_n(state.recent_magnitude.begin(), window_, state.older_magnitude.begin());
        std::copy_n(state.magnitude.begin(), window_, state.recent_magnitude.begin());
        for (int index = 1; index < window_; ++index) {
            const float real = spectrum[index], imaginary = spectrum[window_ * 2 - index];
            state.magnitude[index] = std::sqrt(real * real + imaginary * imaginary);
        }
    }
}

void ElasticClassicSpectral::select_peaks() {
    auto& state = state_;
    const float scale = static_cast<float>(window_ * 2) / (static_cast<float>(input_hop_) * two_pi);
    for (int index = 0; index < window_; ++index) {
        int assignment = static_cast<int>(std::floor(scale * state.advance[index] + 0.5f));
        if (assignment < 1) assignment = index;
        else if (assignment > window_ - 1) assignment = window_ - 1;
        state.assignment[index] = assignment;
    }
    state.scratch[0] = 1;
    int raw_count = 0;
    for (int index = 1; index < window_; ++index) {
        state.scratch[index] = state.assignment[index] - index;
        if (state.scratch[index] <= 0 && state.scratch[index - 1] > 0) state.peaks[raw_count++] = index;
    }
    int selected = 0;
    if (raw_count) {
        int maximum_bin = 2;
        float maximum = 0.0f;
        for (int index = 2; index < window_; ++index) {
            if (maximum < state.magnitude[index]) {
                maximum = state.magnitude[index];
                maximum_bin = index;
            }
        }
        int cursor = 1;
        if (state.peaks[0] < window_ / 32) {
            cursor = 0;
            while (cursor < raw_count && state.peaks[cursor] < window_ / 32) {
                const int bin = state.peaks[cursor];
                const bool shape = bin < 2 ? state.magnitude[bin + 1] <= state.magnitude[bin] :
                    state.magnitude[bin - 2] <= state.magnitude[bin - 1] ||
                    state.magnitude[bin + 2] <= state.magnitude[bin + 1];
                if (shape && (bin >= maximum_bin || static_cast<double>(maximum) * 0.03 < state.magnitude[bin])) {
                    state.scratch[selected++] = bin;
                }
                ++cursor;
            }
            // The original returns to candidate 1 when no low-bin peak was retained.
            if (!selected) cursor = 1;
        }
        if (cursor == 1) {
            const int bin = state.peaks[1];
            if (state.magnitude[state.peaks[2]] <= state.magnitude[bin] ||
                state.magnitude[bin] < state.magnitude[state.peaks[0]]) state.scratch[selected++] = bin;
            cursor = 2;
        }
        for (; cursor < raw_count && state.peaks[cursor] < window_; ++cursor) {
            const int bin = state.peaks[cursor];
            if (state.magnitude[state.peaks[cursor + 1]] <= state.magnitude[bin] &&
                state.magnitude[state.peaks[cursor - 1]] <= state.magnitude[bin]) state.scratch[selected++] = bin;
        }
        std::copy_n(state.scratch.begin(), selected, state.peaks.begin());
    }
    state.peak_count = selected;
    state.peaks[selected] = window_ - 1;
    int cursor = 1;
    for (int index = 0; index < window_; ++index) {
        if (cursor <= selected) {
            const int target = state.assignment[index];
            while (cursor != selected && state.peaks[cursor] &&
                   std::abs(target - state.peaks[cursor]) < std::abs(target - state.peaks[cursor - 1])) ++cursor;
            state.assignment[index] = state.peaks[cursor - 1];
            cursor = std::max(1, cursor - 2);
        }
    }
}

void ElasticClassicSpectral::transient_coefficients() {
    auto& state = state_;
    const float ratio = stretch_percent_ * 0.01f;
    state.coefficients[0] = ratio;
    float maximum = 0.0f;
    for (int peak = 0; peak < state.peak_count; ++peak) maximum = std::max(maximum, state.magnitude[state.peaks[peak]]);
    const float threshold = maximum * 0.005f;
    int bin = 1;
    for (int peak = 0; peak < state.peak_count; ++peak) {
        const int center = state.peaks[peak];
        if (threshold < state.magnitude[center]) {
            float energy = 0.0f, difference = 0.0f;
            const auto& history = ((stretch_percent_ > 80.0f && input_hop_ == window_ / 2) ||
                                  (stretch_percent_ > 50.0f && input_hop_ <= window_ / 4)) ?
                state.recent_magnitude : state.older_magnitude;
            while (bin < window_ && state.assignment[bin] <= center) {
                const float previous = history[bin];
                energy = previous * previous + energy;
                const float delta = state.magnitude[bin] - previous;
                difference = delta * delta + difference;
                ++bin;
            }
            const float inverse_energy = 1.0f / (energy + 9.999999350456404e-39f);
            state.inverse_energy[peak] = inverse_energy;
            state.relative_difference[peak] = inverse_energy * difference;
            state.coefficients[peak] = state.relative_difference[peak] <= 1.0f ? ratio : 1.0f;
        } else state.coefficients[peak] = ratio;
    }
}

std::vector<float> ElasticClassicSpectral::synthesize_phase(int channel_index) {
    auto& state = state_;
    auto& channel = state.channels[channel_index];
    std::vector<float> synthesis(window_ * 2, 0.0f);
    if (state.peak_count) {
        for (int peak = 0; peak < state.peak_count; ++peak) {
            const int bin = state.peaks[peak];
            float phase;
            if (channel_index == 0) {
                if (state.coefficients[peak] == 1.0f) {
                    state.advance[bin] = advance_phase(state.phase[bin], channel.previous_output_phase[bin], state.expected_phase[bin]);
                }
                phase = wrapped_phase(state.advance[bin] * state.coefficients[peak] + channel.previous_output_phase[bin]);
            } else phase = (state.phase[bin] - state.reference_input_phase[bin]) + state.reference_output_phase[bin];
            state.synthesis_phase[bin] = phase;
            const float rotation = phase - state.phase[bin];
            state.rotation[bin] = rotation;
            state.cosine[bin] = static_cast<float>(std::cos(static_cast<double>(rotation)));
            state.sine[bin] = static_cast<float>(std::sin(static_cast<double>(rotation)));
        }
        const auto& spectrum = channel.analysis_spectrum;
        for (int bin = 1; bin < window_; ++bin) {
            const int peak = state.assignment[bin];
            channel.previous_output_phase[bin] = state.rotation[peak] + state.phase[bin];
            const float real = spectrum[bin], imaginary = spectrum[window_ * 2 - bin];
            synthesis[bin] = real * state.cosine[peak] - imaginary * state.sine[peak];
            synthesis[window_ * 2 - bin] = real * state.sine[peak] + imaginary * state.cosine[peak];
        }
        for (int bin : {0, window_}) {
            const float contribution = static_cast<float>(std::cos(static_cast<double>(state.synthesis_phase[bin]))) * state.magnitude[bin];
            synthesis[bin] = contribution + contribution;
        }
    }
    std::copy_n(state.phase.begin(), window_, channel.previous_input_phase.begin());
    if (channel_index == 0) {
        state.reference_input_phase = channel.previous_input_phase;
        state.reference_output_phase = channel.previous_output_phase;
    }
    return synthesis;
}

std::optional<std::vector<std::vector<float>>> ElasticClassicSpectral::process(const std::vector<std::vector<float>>& input) {
    if (!window_ || input.size() != state_.channels.size()) return std::nullopt;
    for (const auto& channel : input) {
        if (channel.size() != static_cast<std::size_t>(input_hop_)) return std::nullopt;
        for (float value : channel) if (!std::isfinite(value) || std::fabs(value) > 32.0f) return std::nullopt;
    }
    std::vector<std::vector<float>> result(input.size());
    for (std::size_t index = 0; index < input.size(); ++index) {
        auto& channel = state_.channels[index];
        channel.analysis_spectrum = *channel.frames.analyze(input[index].data(), input[index].size());
        analyze_phase(static_cast<int>(index));
        if (!index) {
            select_peaks();
            if (state_.peak_count) transient_coefficients();
        }
        const auto spectrum = synthesize_phase(static_cast<int>(index));
        result[index] = *channel.frames.synthesize(spectrum.data(), spectrum.size());
    }
    return result;
}

} // namespace elastik_state
