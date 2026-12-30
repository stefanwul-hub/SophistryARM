#pragma once

#include <cstdint>

namespace elastik_state {

enum class WaveWriteStatus : uint8_t {
    Complete, InvalidInput, UnsupportedFormat, CannotOpen, CannotWrite, CannotRead, SourceUnavailable
};

struct WaveWriterIO {
    void* context;
    bool (*open)(void*);
    bool (*write)(void*, const unsigned char*, int bytes);
    void (*seek)(void*, int position);
    void (*close)(void*);
};

// Metadata-free GNWaveWriter used by the offline render factory. The caller
// owns the byte sink and supplies initialized planar float buffers. This is
// serialized code; callbacks do not throw. Format/channel counts and byte
// totals must stay in the supported positive signed-32-bit file domain.
class OriginalWaveWriter {
public:
    explicit OriginalWaveWriter(WaveWriterIO io) : io_(io) {}
    OriginalWaveWriter(const OriginalWaveWriter&) = delete;
    OriginalWaveWriter& operator=(const OriginalWaveWriter&) = delete;
    WaveWriteStatus open(unsigned channels, double rate, unsigned format);
    WaveWriteStatus append(float* const* audio, int frames);
    // Original close ignores header-patch write return values. The physical
    // file adapter additionally reports OS I/O failures to its caller.
    void close();
    bool opened() const noexcept { return opened_; }
    int frames() const noexcept { return frames_; }
    unsigned format() const noexcept { return format_; }
    unsigned channels() const noexcept { return channels_; }
    int sample_rate() const noexcept { return rate_; }
    int sample_bytes() const noexcept { return bytes_; }
    int format_tag() const noexcept { return tag_; }

private:
    bool valid() const noexcept;
    bool u16(unsigned);
    bool u32(uint32_t);
    WaveWriterIO io_;
    bool opened_ = false;
    int frames_ = 0, rate_ = 0, bytes_ = 0, tag_ = 0;
    unsigned channels_ = 0, format_ = 0;
};

// The GNSoundFile append layer clips before GNWaveWriter conversion. The
// constants intentionally retain the original approximate decimal limits.
float original_wave_clip_limit(unsigned format) noexcept;
bool clip_original_wave_input(float* const* audio, unsigned channels, int frames, unsigned format) noexcept;

} // namespace elastik_state
