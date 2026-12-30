#include "OriginalWaveFile.h"
#include "OriginalLegacyPath.h"
#include "OriginalWave.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace elastik_state {
namespace {
struct Sink {
    const std::filesystem::path& path;
    std::FILE* file = nullptr;
    bool failed = false;
    ~Sink() { if (file) std::fclose(file); }
    static bool open(void* p) { auto& s = *static_cast<Sink*>(p); s.file = std::fopen(s.path.c_str(), "wb"); return s.file != nullptr; }
    static bool write(void* p, const unsigned char* bytes, int count) {
        auto& s = *static_cast<Sink*>(p);
        const bool ok = std::fwrite(bytes, 1, std::size_t(count), s.file) == std::size_t(count);
        s.failed |= !ok; return ok;
    }
    static void seek(void* p, int at) { auto& s = *static_cast<Sink*>(p); s.failed |= std::fseek(s.file, at, SEEK_SET) != 0; }
    static void close(void* p) {
        auto& s = *static_cast<Sink*>(p); s.failed |= std::fclose(s.file) != 0; s.file = nullptr;
    }
    WaveWriterIO io() { return {this, open, write, seek, close}; }
};

uint32_t u32(const unsigned char* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
unsigned u16(const unsigned char* p) { return unsigned(p[0]) | unsigned(p[1]) << 8; }
bool cache_layout(const std::vector<unsigned char>& b) {
    if (b.size() < 44 || b.size() > std::size_t(std::numeric_limits<int>::max()) ||
        std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data()+8, "WAVEfmt ", 8) ||
        std::memcmp(b.data()+36, "data", 4) || u32(b.data()+16) != 16 ||
        uint64_t(u32(b.data()+4)) + 8 != b.size() || uint64_t(u32(b.data()+40)) + 44 != b.size()) return false;
    const unsigned tag = u16(b.data()+20), channels = u16(b.data()+22), bits = u16(b.data()+34);
    const uint32_t rate = u32(b.data()+24);
    if (channels < 1 || channels > 8 || rate < 1 || rate > uint32_t(std::numeric_limits<int>::max()) ||
        !((tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (tag == 3 && bits == 32))) return false;
    const unsigned width = bits / 8, alignment = width * channels;
    return u16(b.data()+32) == alignment && u32(b.data()+28) == rate * alignment && u32(b.data()+40) % alignment == 0;
}

struct Cursor {
    const std::vector<unsigned char>& bytes;
    int position = 0;
    bool failed = false;
    static void seek(void* p, int at) { auto& c = *static_cast<Cursor*>(p); c.position = at; }
    static bool read(void* p, unsigned char* destination, int* count) {
        auto& c = *static_cast<Cursor*>(p); const int wanted = *count;
        if (wanted < 0 || c.position < 0 || std::size_t(c.position) > c.bytes.size()) { *count = 0; c.failed = true; return false; }
        const int actual = std::min(wanted, int(c.bytes.size() - std::size_t(c.position)));
        if (actual) std::memcpy(destination, c.bytes.data() + c.position, std::size_t(actual));
        c.position += actual; *count = actual; c.failed |= actual != wanted; return actual == wanted;
    }
    static bool open(void*) { return true; }
    static void retain(void*) {}
    static int tell(void* p) { return static_cast<Cursor*>(p)->position; }
    static int length(void* p) { return int(static_cast<Cursor*>(p)->bytes.size()); }
};

struct EmptyObjects {
    unsigned char tokens[3]{};
    int next = 0;
    static void* create(void* p, int kind, const void*, int) {
        auto& o = *static_cast<EmptyObjects*>(p);
        if ((kind != ElastikWaveDictionary && kind != ElastikWaveArray) || o.next >= 2) return nullptr;
        return &o.tokens[o.next++];
    }
    static void set(void*, void*, const char*, void*) {}
    static void* get(void*, void*, const char*) { return nullptr; }
    static void append(void*, void*, void*) {}
    static int count(void*, void*) { return 0; }
    static unsigned char* bytes(void*, void*) { return nullptr; }
    static void resize(void*, void*, int) {}
    static void* data(void*, int) { return nullptr; }
    static void* decode(void*, bool, void*) { return nullptr; }
    static const char* name(void*, void*) { return ""; }
    static void* allocate(void*, int) { return nullptr; }
    ElastikOriginalWaveObjects api() { return {this,create,set,get,append,count,bytes,resize,data,decode,name,allocate}; }
};

struct Sample {
    std::vector<unsigned char> encoded;
    EmptyObjects objects;
    ElastikOriginalWave wave{};
    ElastikOriginalFileOpenState open{};
    ElastikOriginalSampleFile file{};
    ElastikOriginalFileReader reader{};
    static int frames(void* p) { return static_cast<Sample*>(p)->wave.frames; }
    static bool read(void* p, float* const* output, int first, int count) {
        const auto& s = *static_cast<Sample*>(p);
        if (first < 0 || count < 0 || first > s.wave.frames || count > s.wave.frames - first || (count && !output)) return false;
        if (!count) return true;
        try {
            Cursor cursor{s.encoded};
            std::vector<unsigned char> scratch(8192, 0);
            ElastikOriginalReadBuffer buffer{scratch.data(), int(scratch.size())};
            const ElastikOriginalByteIO io{&cursor, Cursor::seek, Cursor::read};
            elastik_original_read_buffered_pcm(&buffer, output, first, count, s.file.sample_format,
                                              s.file.channel_format, s.wave.data_offset, &io);
            return !cursor.failed;
        } catch (...) { return false; }
    }
    static void lock(void*) {}
    ElastikWaveStatus initialize() {
        Cursor cursor{encoded}; wave.metadata = &objects.tokens[2];
        const ElastikOriginalWaveIO io{{&cursor,Cursor::seek,Cursor::read},Cursor::open,Cursor::retain,
                                      Cursor::tell,Cursor::length,false,nullptr};
        const auto api = objects.api();
        const auto status = elastik_original_wave_open(&wave, &io, &api);
        if (status != ElastikWaveOk) return status;
        if (objects.next != 2) return ElastikWaveUnsupported;
        reader.samples = {this, frames, read};
        file.known_frames = wave.frames;
        file.channel_format = elastik_original_wave_channel_format(&wave);
        file.sample_rate = wave.sample_rate;
        file.sample_format = elastik_original_wave_sample_format(&wave);
        file.reader = &reader.samples; file.lock = file.unlock = lock;
        open.file = &file; open.primary = &reader; open.file_kind = 2; open.metadata = wave.metadata;
        return ElastikWaveOk;
    }
};
}

WaveWriteStatus write_rendered_wave_file(const std::filesystem::path& path, const ElastikOriginalSampleFile& source) {
    if (!source.reader || !source.reader->read || (!source.known_frames && !source.reader->frame_count) || !source.lock || !source.unlock)
        return WaveWriteStatus::SourceUnavailable;
    const int frames = elastik_original_file_frame_count(&source);
    const unsigned channels = source.channel_format & 0x100u ? source.channel_format & 0xffu : source.channel_format;
    const int width = elastik_original_sample_bytes(source.sample_format);
    if (source.separate_channel_readers == 1 &&
        (channels != 2 || !source.channel_readers || !source.channel_readers[0] || !source.channel_readers[1] ||
         !source.channel_readers[0]->read || !source.channel_readers[1]->read)) return WaveWriteStatus::SourceUnavailable;
    if (frames < 0 || channels < 1 || channels > 8 || width < 1 ||
        int64_t(frames) * channels * width + 44 > std::numeric_limits<int>::max()) return WaveWriteStatus::InvalidInput;
    Sink sink{path}; OriginalWaveWriter writer(sink.io());
    auto status = writer.open(source.channel_format, source.sample_rate, source.sample_format);
    if (status == WaveWriteStatus::Complete) {
        std::vector<std::vector<float>> values(channels, std::vector<float>(512)); std::vector<float*> audio;
        for (auto& channel : values) audio.push_back(channel.data());
        int first = 0;
        do {
            const int count = std::min(512, frames - first);
            if (!elastik_original_read_file_channels(&source, audio.data(), first, count)) { status = WaveWriteStatus::CannotRead; break; }
            if (!clip_original_wave_input(audio.data(), source.channel_format, count, source.sample_format)) { status = WaveWriteStatus::InvalidInput; break; }
            status = writer.append(audio.data(), count);
            if (status != WaveWriteStatus::Complete) break;
            first += count;
        } while (first < frames);
    }
    writer.close();
    return status == WaveWriteStatus::Complete && sink.failed ? WaveWriteStatus::CannotWrite : status;
}

RenderedWaveFile open_rendered_wave_file(const std::filesystem::path& path) {
    std::unique_ptr<std::FILE, int(*)(std::FILE*)> stream(std::fopen(path.c_str(), "rb"), std::fclose);
    if (!stream) return {WaveWriteStatus::CannotOpen, {}};
    if (std::fseek(stream.get(), 0, SEEK_END)) return {WaveWriteStatus::CannotRead, {}};
    const long length = std::ftell(stream.get());
    if (length < 44 || uint64_t(length) > uint64_t(std::numeric_limits<int>::max()) || std::fseek(stream.get(), 0, SEEK_SET))
        return {WaveWriteStatus::UnsupportedFormat, {}};
    auto sample = std::make_shared<Sample>(); sample->encoded.resize(std::size_t(length));
    if (std::fread(sample->encoded.data(), 1, sample->encoded.size(), stream.get()) != sample->encoded.size()) return {WaveWriteStatus::CannotRead, {}};
    if (!cache_layout(sample->encoded)) return {WaveWriteStatus::UnsupportedFormat, {}};
    const auto status = sample->initialize();
    if (status != ElastikWaveOk) return {status == ElastikWaveCannotRead ? WaveWriteStatus::CannotRead : WaveWriteStatus::UnsupportedFormat, {}};
    return {WaveWriteStatus::Complete, OpenedSample(sample, &sample->open)};
}

std::u16string WaveCacheFiles::append(void*, std::u16string_view root, std::u16string_view part) {
    std::u16string result(root);
    if ((root.empty() || !original_path::is(root.back(), '/')) && (part.empty() || !original_path::is(part.front(), '/'))) result += u'/';
    result += part; return result;
}
bool WaveCacheFiles::directory(void*, std::u16string_view name) {
    try { std::error_code error; return std::filesystem::is_directory(std::filesystem::path(name), error); } catch (...) { return false; }
}
bool WaveCacheFiles::create_directory(void*, std::u16string_view name) {
    try { std::error_code error; return std::filesystem::create_directories(std::filesystem::path(name), error) ||
                (!error && std::filesystem::is_directory(std::filesystem::path(name), error)); } catch (...) { return false; }
}
bool WaveCacheFiles::is_file(void*, std::u16string_view name) {
    try { std::error_code error; return std::filesystem::is_regular_file(std::filesystem::path(name), error); } catch (...) { return false; }
}
int32_t WaveCacheFiles::size(void*, std::u16string_view name) {
    try {
        std::error_code error; const auto bytes = std::filesystem::file_size(std::filesystem::path(name), error);
        return error || bytes > uintmax_t(std::numeric_limits<int32_t>::max()) ? -1 : int32_t(bytes);
    } catch (...) { return -1; }
}
std::optional<double> WaveCacheFiles::date(void*, std::u16string_view name) {
    try {
        std::error_code error; const auto time = std::filesystem::last_write_time(std::filesystem::path(name), error);
        return error ? std::nullopt : std::optional<double>(std::chrono::duration<double>(time.time_since_epoch()).count());
    } catch (...) { return std::nullopt; }
}
bool WaveCacheFiles::remove(void*, std::u16string_view name) {
    try { std::error_code error; return std::filesystem::remove(std::filesystem::path(name), error); } catch (...) { return false; }
}
OpenedSample WaveCacheFiles::open(void* p, std::u16string_view name) {
    try {
        auto& files = *static_cast<WaveCacheFiles*>(p);
        auto sample = open_rendered_wave_file(std::filesystem::path(name)).sample;
        files.opened_paths_.erase(std::remove_if(files.opened_paths_.begin(), files.opened_paths_.end(),
            [](const OpenedPath& item) { return item.sample.expired(); }), files.opened_paths_.end());
        if (sample) files.opened_paths_.push_back({sample, std::u16string(name)});
        return sample;
    } catch (...) { return {}; }
}
std::optional<std::u16string> WaveCacheFiles::path_for(const OpenedSample& sample) const {
    if (sample) for (const auto& item : opened_paths_) if (item.sample.lock() == sample) return item.path;
    return std::nullopt;
}
double WaveCacheFiles::now(void*) { return std::chrono::duration<double>(std::filesystem::file_time_type::clock::now().time_since_epoch()).count(); }
void WaveCacheFiles::preference(void* p, int32_t value) {
    auto& files = *static_cast<WaveCacheFiles*>(p); files.requested_limit_ = value;
    if (files.save_limit_) files.save_limit_(files.preference_context_, value);
}
RenderCachePlatform WaveCacheFiles::platform() { return {this,append,directory,create_directory,is_file,size,date,remove,open,now,preference}; }

std::vector<std::u16string> WaveCacheFiles::children(void*, std::u16string_view name) {
    try {
        std::error_code error; std::vector<std::u16string> result;
        std::filesystem::directory_iterator entry(std::filesystem::path(name), error), end;
        while (!error && entry != end) {
            const auto status = entry->symlink_status(error);
            if (error) break;
            if (!std::filesystem::is_symlink(status)) result.push_back(entry->path().u16string());
            entry.increment(error);
        }
        return result;
    } catch (...) { return {}; }
}
bool WaveCacheFiles::sound_file(void*, std::u16string_view name) {
    try {
        const std::filesystem::path path(name); auto extension = path.extension().u16string();
        for (auto& ch : extension) if (ch >= u'A' && ch <= u'Z') ch = char16_t(ch + u'a' - u'A');
        return (extension == u".wav" || extension == u".wave") && bool(open_rendered_wave_file(path).sample);
    } catch (...) { return false; }
}
std::optional<std::u16string> WaveCacheFiles::default_directory(void* p) {
    const auto& path = static_cast<WaveCacheFiles*>(p)->default_directory_;
    // The original default resolver (0x79886) creates its directory before
    // the setter stores the preference. Its creation exception maps to an
    // absent result at this native service boundary.
    if (path.empty() || (!directory(p, path) && !create_directory(p, path))) return std::nullopt;
    return path;
}
void WaveCacheFiles::directory_preference(void* p, std::u16string_view name) {
    auto& files = *static_cast<WaveCacheFiles*>(p); files.requested_directory_ = std::u16string(name);
    if (files.save_directory_) files.save_directory_(files.preference_context_, name);
}
bool WaveCacheFiles::remove_directory(void* p, std::u16string_view name) { return remove(p, name); }
void WaveCacheFiles::remove_failed(void*, std::u16string_view) {}
RenderCacheDirectoryPlatform WaveCacheFiles::directory_platform(std::u16string fallback) {
    default_directory_ = std::move(fallback);
    return {this, children, sound_file, default_directory, directory_preference, remove_directory, remove_failed};
}

} // namespace elastik_state
