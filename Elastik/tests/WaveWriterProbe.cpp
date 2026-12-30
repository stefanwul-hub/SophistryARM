#include "../src/OriginalWaveWriter.h"
#include "WaveTestPatterns.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace {
using namespace elastik_state;
struct Sink {
    std::FILE* file = std::tmpfile();
    bool open_ok = true, closed = false;
    int fail = -1, partial = 0, maximum = -1, writes = 0;
    std::vector<std::array<int, 5>> events;
    ~Sink() { if (file) std::fclose(file); }
    static Sink& self(void* p) { return *static_cast<Sink*>(p); }
    static bool open(void* p) {
        auto& s = self(p); s.events.push_back({0, 0, int(s.open_ok), 0, 0}); return s.open_ok && s.file;
    }
    static bool write(void* p, const unsigned char* data, int bytes) {
        auto& s = self(p); const int at = int(std::ftell(s.file));
        int count = s.maximum < 0 ? bytes : (bytes < s.maximum ? bytes : s.maximum);
        const bool forced = s.writes++ == s.fail;
        if (forced && count > s.partial) count = s.partial;
        const auto actual = std::fwrite(data, 1, std::size_t(count), s.file);
        const bool ok = !forced && actual == std::size_t(bytes);
        s.events.push_back({1, at, bytes, int(actual), int(ok)}); return ok;
    }
    static void seek(void* p, int at) {
        auto& s = self(p); s.events.push_back({2, at, 0, 0, 0}); std::fseek(s.file, at, SEEK_SET);
    }
    static void close(void* p) {
        auto& s = self(p); s.events.push_back({3, int(std::ftell(s.file)), 0, 0, 0}); std::fflush(s.file); s.closed = true;
    }
    WaveWriterIO io() { return {this, open, write, seek, close}; }
    std::vector<unsigned char> bytes() {
        std::fflush(file); const long saved = std::ftell(file); std::fseek(file, 0, SEEK_END); const long length = std::ftell(file);
        std::fseek(file, 0, SEEK_SET); std::vector<unsigned char> result(static_cast<std::size_t>(length));
        if (length && std::fread(result.data(), 1, std::size_t(length), file) != std::size_t(length)) return {};
        std::fseek(file, saved, SEEK_SET); return result;
    }
};
template<class T> bool write(T value) { return std::fwrite(&value, sizeof(value), 1, stdout) == 1; }
bool validation() {
    Sink sink; if (!sink.file) return false;
    OriginalWaveWriter bad({}); int passed = 0;
    passed += bad.open(2, 44100, 0x44) == WaveWriteStatus::InvalidInput;
    OriginalWaveWriter writer(sink.io());
    for (unsigned channels : {0u, 9u}) passed += writer.open(channels, 44100, 0x44) == WaveWriteStatus::InvalidInput;
    for (double rate : {0.0, -1.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
        passed += writer.open(2, rate, 0x44) == WaveWriteStatus::InvalidInput;
    for (unsigned format : {0u, 3u, 0x14u, 9999u}) passed += writer.open(2, 44100, format) == WaveWriteStatus::UnsupportedFormat;
    if (writer.open(2, 44100, 0x44) != WaveWriteStatus::Complete) return false;
    const auto count = sink.events.size();
    passed += writer.open(2, 44100, 0x44) == WaveWriteStatus::InvalidInput;
    float sample = 0; float* audio[]{&sample, &sample};
    passed += writer.append(audio, -1) == WaveWriteStatus::InvalidInput;
    passed += writer.append(nullptr, 1) == WaveWriteStatus::InvalidInput;
    passed += writer.append(audio, std::numeric_limits<int>::max()) == WaveWriteStatus::InvalidInput;
    return write(passed) && write(int(writer.frames() == 0 && writer.opened() && count == sink.events.size()));
}
bool run(int blocks) {
    if (blocks == 0) return validation();
    if (blocks < 0 || blocks > 32) return false;
    int h[8]; double rate;
    if (std::fread(h, 4, 8, stdin) != 8 || std::fread(&rate, 8, 1, stdin) != 1) return false;
    // channel-format, sample-format, profile, clip, open-ok, fail-write,
    // partial-on-failure, maximum-write; lengths follow.
    const unsigned channels = unsigned(h[0]) & 0x100u ? unsigned(h[0]) & 0xffu : unsigned(h[0]);
    if (channels < 1 || channels > 8 || h[2] < 0 || h[2] > 2 || h[6] < 0 || h[7] < -1) return false;
    std::vector<int> lengths(blocks); if (std::fread(lengths.data(), 4, blocks, stdin) != std::size_t(blocks)) return false;
    Sink sink; if (!sink.file) return false;
    sink.open_ok = bool(h[4]); sink.fail = h[5]; sink.partial = h[6]; sink.maximum = h[7];
    OriginalWaveWriter writer(sink.io()); const auto opened = writer.open(unsigned(h[0]), rate, unsigned(h[1]));
    std::vector<int> status(blocks, -1); std::vector<uint32_t> mutations;
    bool active = opened == WaveWriteStatus::Complete;
    for (int block = 0; block < blocks; ++block) {
        const int frames = lengths[block]; if (frames < 0 || frames > 4096) return false;
        std::vector<std::vector<float>> values(channels, std::vector<float>(frames ? frames : 1)); std::vector<float*> audio;
        for (unsigned channel = 0; channel < channels; ++channel) {
            for (int i = 0; i < frames; ++i) { const auto bits = elastik_test::pattern(h[2], channel, i, block); std::memcpy(&values[channel][i], &bits, 4); }
            audio.push_back(values[channel].data());
        }
        if (active) {
            if (h[3] && !clip_original_wave_input(audio.data(), unsigned(h[0]), frames, unsigned(h[1]))) return false;
            const auto code = writer.append(audio.data(), frames); status[block] = int(code); active = code == WaveWriteStatus::Complete;
        }
        for (const auto& channel : values) for (int i = 0; i < frames; ++i) { uint32_t bits; std::memcpy(&bits, &channel[i], 4); mutations.push_back(bits); }
    }
    writer.close(); writer.close();
    if (!write(opened) || !write(blocks)) return false;
    for (int code : status) if (!write(code)) return false;
    const int fields[]{int(writer.opened()),writer.frames(),int(writer.format()),int(writer.channels()),writer.sample_rate(),writer.sample_bytes(),writer.format_tag(),int(sink.closed)};
    if (std::fwrite(fields, 4, 8, stdout) != 8 || !write(int(mutations.size())) ||
        (!mutations.empty() && std::fwrite(mutations.data(), 4, mutations.size(), stdout) != mutations.size())) return false;
    const auto bytes = sink.bytes();
    return write(int(bytes.size())) && (bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), stdout) == bytes.size()) &&
        write(int(sink.events.size())) && (sink.events.empty() || std::fwrite(sink.events.data(), sizeof(std::array<int,5>), sink.events.size(), stdout) == sink.events.size());
}
} // namespace
int main() { int count; if (std::fread(&count, 4, 1, stdin) != 1) return 2; return run(count) && std::fflush(stdout) == 0 ? 0 : 2; }
