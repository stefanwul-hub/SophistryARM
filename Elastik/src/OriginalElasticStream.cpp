#include "OriginalElasticStream.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace elastik_state {

bool ElasticClassicStream::initialize(int block_frames, int channels, float sample_rate, int quality_mode,
                                     float stretch, float pitch) {
    return initialize_with_policy(block_frames, channels, sample_rate, quality_mode, stretch, pitch, false);
}

bool ElasticClassicStream::initialize_preserving_stretch(int block_frames, int channels, float sample_rate,
    int quality_mode, float stretch, float pitch) {
    return initialize_with_policy(block_frames, channels, sample_rate, quality_mode, stretch, pitch, true);
}

bool ElasticClassicStream::initialize_with_policy(int block_frames, int channels, float sample_rate,
    int quality_mode, float stretch, float pitch, bool preserve_stretch) {
    const float product = stretch * pitch;
    if (block_frames < 1 || block_frames > 4096 || channels < 1 || channels > 2 || quality_mode < 0 || quality_mode > 2 ||
        !std::isfinite(sample_rate) || sample_rate <= 0.0f || !std::isfinite(stretch) || !std::isfinite(pitch) ||
        pitch < 0.25f || pitch > 4.0f || product < 0.1f || product > 10.0f) return false;
    ElasticClassicStream updated;
    auto& state = updated.state_;
    state.window = sample_rate < 32000.0f ? 1024 : sample_rate < 64000.0f ? 2048 :
                   sample_rate < 128000.0f ? 4096 : sample_rate < 256000.0f ? 8192 : 16384;
    if (quality_mode == 1) state.window *= 2;
    state.input_hop = static_cast<double>(product) <= 1.65 ? state.window / (quality_mode == 2 ? 4 : 2) :
                      static_cast<double>(product) <= 2.2 ? state.window / 4 :
                      static_cast<double>(product) <= 3.2 ? state.window / 8 :
                      static_cast<double>(product) <= 4.2 ? state.window / 16 : state.window / 32;
    state.output_hop = static_cast<int>(static_cast<float>(state.input_hop) * product) & ~1;
    state.product = static_cast<float>(state.output_hop) / static_cast<float>(state.input_hop);
    state.inverse_product = 1.0f / state.product;
    state.pitch = preserve_stretch ? (1.0f / stretch) * state.product : pitch;
    state.inverse_pitch = 1.0f / state.pitch;
    state.block_frames = block_frames;
    state.output_position = (1 - (state.window / 2) / state.input_hop) * state.output_hop - state.window / 2;
    updated.channels_ = channels;
    updated.capacity_ = state.window * 16;
    if (!updated.core_.initialize(state.window, state.input_hop, state.output_hop, channels)) return false;
    updated.resamplers_.resize(channels);
    for (auto& resampler : updated.resamplers_) if (!resampler.initialize(3, updated.capacity_, 1)) return false;
    updated.input_.assign(channels, std::vector<float>(updated.capacity_));
    updated.output_.assign(channels, std::vector<float>(updated.capacity_ * 2));
    *this = std::move(updated);
    return true;
}

int ElasticClassicStream::required_frames() const noexcept {
    if (!channels_) return -1;
    int position = state_.output_position;
    int needed = -state_.available_input;
    while (position < state_.block_frames) {
        needed += state_.input_hop;
        position += state_.output_hop;
    }
    if (state_.pitch != 1.0f && needed > 0) {
        const auto count = resamplers_[0].input_frames_for(needed, state_.pitch, 1.0f);
        return count ? *count : -1;
    }
    return std::max(needed, 0);
}

bool ElasticClassicStream::valid_output(float* const* output) const noexcept {
    if (!channels_ || !output) return false;
    for (int channel = 0; channel < channels_; ++channel) if (!output[channel]) return false;
    return true;
}

bool ElasticClassicStream::append(const float* const* input, int frames) {
    if (!input || frames < 1 || frames > capacity_) return false;
    const double upper = state_.pitch == 1.0f ? frames : std::ceil(frames / static_cast<double>(state_.pitch)) + 2.0;
    if (upper > capacity_ - state_.available_input) return false;
    for (int channel = 0; channel < channels_; ++channel) {
        if (!input[channel]) return false;
        for (int index = 0; index < frames; ++index) {
            if (!std::isfinite(input[channel][index]) || std::fabs(input[channel][index]) > 32.0f) return false;
        }
    }
    std::vector<std::vector<float>> samples(channels_, std::vector<float>(frames));
    for (int index = 0; index < frames; ++index) {
        if (channels_ == 1) samples[0][index] = input[0][index];
        else if (state_.pitch == 1.0f) {
            samples[0][index] = input[0][index] * 0.5f + input[1][index] * 0.5f;
            samples[1][index] = input[0][index] * 0.5f + input[1][index] * -0.5f;
        } else {
            samples[0][index] = (input[0][index] + input[1][index]) * 0.5f;
            samples[1][index] = (input[0][index] - input[1][index]) * 0.5f;
        }
    }
    int appended = frames;
    for (int channel = 0; channel < channels_; ++channel) {
        if (state_.pitch != 1.0f) {
            auto result = resamplers_[channel].process(samples[channel].data(), frames, state_.pitch, 1.0f);
            if (result.status != ElasticResampleStatus::Ready) return false;
            samples[channel] = std::move(result.interleaved);
            appended = result.frames;
        }
        std::copy(samples[channel].begin(), samples[channel].end(), input_[channel].begin() + state_.available_input);
    }
    state_.available_input += appended;
    return true;
}

bool ElasticClassicStream::step() {
    std::vector<std::vector<float>> hop(channels_);
    for (int channel = 0; channel < channels_; ++channel) {
        hop[channel].assign(input_[channel].begin(), input_[channel].begin() + state_.input_hop);
    }
    const auto rendered = core_.process(hop);
    if (!rendered) return false;
    for (int channel = 0; channel < channels_; ++channel) {
        std::copy((*rendered)[channel].begin(), (*rendered)[channel].end(),
                  output_[channel].begin() + capacity_ + state_.output_position);
    }
    state_.stage = channels_ * 5;
    return true;
}

void ElasticClassicStream::emit(float* const* output, int frames) {
    state_.output_position -= frames;
    for (int index = 0; index < frames; ++index) {
        const float mid = output_[0][capacity_ + index];
        if (channels_ == 1) output[0][index] = mid;
        else {
            const float side = output_[1][capacity_ + index];
            output[0][index] = mid + side;
            output[1][index] = mid - side;
        }
    }
    for (auto& channel : output_) {
        std::memmove(channel.data() + capacity_, channel.data() + capacity_ + frames,
                     static_cast<std::size_t>(state_.output_position) * sizeof(float));
    }
}

int ElasticClassicStream::process(const float* const* input, int frames, float* const* output) {
    if (!valid_output(output) || frames < 0 || (frames && !append(input, frames))) return -2;
    if (state_.available_input >= state_.input_hop) {
        while (state_.output_position < state_.block_frames && state_.available_input >= state_.input_hop) {
            if (!step()) return -2;
            state_.available_input -= state_.input_hop;
            for (auto& channel : input_) {
                std::memmove(channel.data(), channel.data() + state_.input_hop,
                             static_cast<std::size_t>(state_.available_input) * sizeof(float));
            }
            state_.output_position += state_.output_hop;
        }
    } else {
        const int tail_limit = ((state_.window / 2) / state_.input_hop - 1) * state_.output_hop + state_.window / 2;
        if (!input && state_.tail_produced < tail_limit) {
            for (auto& channel : input_) std::fill_n(channel.begin(), state_.input_hop, 0.0f);
            if (!step()) return -2;
            state_.tail_produced += state_.output_hop;
            state_.output_position += state_.output_hop;
            if (state_.tail_produced > tail_limit) state_.output_position -= state_.tail_produced - tail_limit;
        }
    }
    if (state_.output_position < state_.block_frames) return -1;
    emit(output, state_.block_frames);
    return 0;
}

int ElasticClassicStream::drain(float* const* output) {
    if (!valid_output(output) || state_.output_position < 0 || state_.output_position >= state_.block_frames) return -1;
    const int frames = state_.output_position;
    emit(output, frames);
    return frames;
}

} // namespace elastik_state
