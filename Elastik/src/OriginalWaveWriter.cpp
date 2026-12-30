#include "OriginalWaveWriter.h"
#include "OriginalSampleFormat.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace elastik_state {
namespace {
unsigned normalized(unsigned format) {
    switch (format) {
        case 0x40: return 0x10;
        case 0x41: return 0x11;
        case 0x42: return 0x12;
        case 0x43: return 0x45;
        case 0x44: return 0x13;
        default: return format;
    }
}
bool supported(unsigned format) {
    return (format >= 0x10 && format <= 0x13) || (format >= 0x40 && format <= 0x45);
}
float bits(uint32_t word) { float value; std::memcpy(&value, &word, 4); return value; }
}

bool OriginalWaveWriter::valid() const noexcept { return io_.open && io_.write && io_.seek && io_.close; }

bool OriginalWaveWriter::u16(unsigned value) {
    const unsigned char data[]{static_cast<unsigned char>(value), static_cast<unsigned char>(value >> 8)};
    return io_.write(io_.context, data, 2);
}
bool OriginalWaveWriter::u32(uint32_t value) {
    const unsigned char data[]{static_cast<unsigned char>(value), static_cast<unsigned char>(value >> 8),
                               static_cast<unsigned char>(value >> 16), static_cast<unsigned char>(value >> 24)};
    return io_.write(io_.context, data, 4);
}

WaveWriteStatus OriginalWaveWriter::open(unsigned channels, double rate, unsigned format) {
    const unsigned count = channels & 0x100u ? channels & 0xffu : channels;
    if (!valid() || opened_ || count < 1 || count > 8 || !std::isfinite(rate) || rate < 1.0 ||
        rate > double(std::numeric_limits<int>::max())) return WaveWriteStatus::InvalidInput;
    if (!supported(format)) return WaveWriteStatus::UnsupportedFormat;
    channels_ = count; rate_ = static_cast<int>(rate); frames_ = 0;
    bytes_ = elastik_original_sample_bytes(format);
    format_ = normalized(format); tag_ = format_ == 0x13 ? 3 : 1;
    if (!io_.open(io_.context)) return WaveWriteStatus::CannotOpen;
    opened_ = true;
    const auto literal = [this](const char* value) {
        return io_.write(io_.context, reinterpret_cast<const unsigned char*>(value), 4);
    };
    if (!literal("RIFF") || !u32(36) || !literal("WAVE") || !literal("fmt ") || !u32(16) ||
        !u16(unsigned(tag_)) || !u16(channels_) || !u32(static_cast<uint32_t>(rate_)) ||
        !u32(channels_ * static_cast<uint32_t>(rate_) * static_cast<unsigned>(bytes_)) ||
        !u16(channels_ * static_cast<unsigned>(bytes_)) || !u16(unsigned(bytes_ * 8)) ||
        !literal("data") || !u32(0)) return WaveWriteStatus::CannotWrite;
    return WaveWriteStatus::Complete;
}

WaveWriteStatus OriginalWaveWriter::append(float* const* audio, int count) {
    if (!valid() || !opened_ || !audio || count < 0 || count > std::numeric_limits<int>::max() - frames_)
        return WaveWriteStatus::InvalidInput;
    const int64_t total = int64_t(count) * bytes_ * channels_;
    if (total > std::numeric_limits<int>::max() ||
        int64_t(frames_ + count) * bytes_ * channels_ + 44 > std::numeric_limits<int>::max()) return WaveWriteStatus::InvalidInput;
    for (unsigned channel = 0; channel < channels_; ++channel) if (count && !audio[channel]) return WaveWriteStatus::InvalidInput;
    std::vector<unsigned char> data(static_cast<std::size_t>(total ? total : int64_t(bytes_) * channels_), 0);
    // malloc(0) is non-null in the original runtime. Keep a valid pointer for
    // the zero-length byte operation and conversion calls as well.
    unsigned char empty = 0;
    auto* out = data.data();
    for (unsigned channel = 0; channel < channels_; ++channel) {
        auto* input = count ? reinterpret_cast<unsigned char*>(audio[channel]) : &empty;
        elastik_original_convert_channel(input, 0x44, 1, 0, out, format_, int(channels_), int(channel), count);
    }
    if (!io_.write(io_.context, out, static_cast<int>(total))) return WaveWriteStatus::CannotWrite;
    frames_ += count;
    return WaveWriteStatus::Complete;
}

void OriginalWaveWriter::close() {
    if (!valid() || !opened_) return;
    const uint32_t bytes = static_cast<uint32_t>(frames_) * static_cast<unsigned>(bytes_) * channels_;
    io_.seek(io_.context, 40); u32(bytes);
    // The metadata-free original does not add a pad byte for odd PCM data.
    io_.seek(io_.context, 4); u32(bytes + 36u);
    io_.close(io_.context);
    opened_ = false;
}

float original_wave_clip_limit(unsigned format) noexcept {
    switch (normalized(format)) {
        case 0x10: return bits(0x3f7ffdf8u);
        case 0x11: case 0x12: return bits(0x3f7fffefu);
        case 0x13: return std::numeric_limits<float>::max();
        case 0x45: return bits(0x3f7dfff8u);
        default: return 0.0f;
    }
}

bool clip_original_wave_input(float* const* audio, unsigned channel_format, int count, unsigned format) noexcept {
    const unsigned channels = channel_format & 0x100u ? channel_format & 0xffu : channel_format;
    if (!supported(format) || channels < 1 || channels > 8 || count < 0 || !audio) return false;
    for (unsigned channel = 0; channel < channels; ++channel) if (count && !audio[channel]) return false;
    const float limit = original_wave_clip_limit(format);
    for (unsigned channel = 0; channel < channels; ++channel) {
        for (int i = 0; i < count; ++i) {
            if (audio[channel][i] > limit) audio[channel][i] = limit;
            if (audio[channel][i] < -limit) audio[channel][i] = -limit;
        }
    }
    return true;
}

} // namespace elastik_state
