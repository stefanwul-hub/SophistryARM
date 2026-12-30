#include "DiskRenderCacheIntegration.h"
#include "WaveTestPatterns.h"
#include <array>
#include <fstream>
#include <iterator>

namespace {
using namespace elastik_state;
struct Directory {
    std::filesystem::path path = elastik_test::DiskRenderCacheIntegration::temporary_directory();
    ~Directory() { std::error_code error; std::filesystem::remove_all(path, error); }
};
struct Source {
    std::vector<std::vector<float>> values;
    bool fail = false;
    int calls = 0;
    ElastikOriginalSampleReader reader{this, frames, read};
    ElastikOriginalSampleFile file{};
    Source(unsigned format, unsigned channels, double rate, int profile, const std::vector<int>& lengths) {
        const unsigned n = channels & 0x100u ? channels & 0xffu : channels;
        values.resize(n);
        for (unsigned channel = 0; channel < n; ++channel) {
            for (std::size_t block = 0; block < lengths.size(); ++block) for (int i = 0; i < lengths[block]; ++i) {
                const uint32_t bits = elastik_test::pattern(profile, channel, i, int(block)); float value;
                std::memcpy(&value, &bits, 4); values[channel].push_back(value);
            }
        }
        file.channel_format = channels; file.sample_rate = rate; file.sample_format = format;
        file.reader = &reader; file.lock = file.unlock = lock;
    }
    static int frames(void* p) { return int(static_cast<Source*>(p)->values[0].size()); }
    static void lock(void*) {}
    static bool read(void* p, float* const* outputs, int first, int count) {
        auto& s = *static_cast<Source*>(p); ++s.calls;
        if (s.fail || first < 0 || count < 0 || first > frames(p) || count > frames(p) - first) return false;
        for (std::size_t c = 0; c < s.values.size(); ++c) if (outputs[c] && count)
            std::memcpy(outputs[c], s.values[c].data()+first, std::size_t(count)*4);
        return true;
    }
};
std::vector<unsigned char> bytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
void save(const std::filesystem::path& path, const std::vector<unsigned char>& b) {
    std::ofstream output(path, std::ios::binary); output.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
template<class T> bool write(T value) { return std::fwrite(&value, sizeof(value), 1, stdout) == 1; }
bool validation() {
    Directory directory; const auto path = directory.path / "guard.wav";
    Source s(0x44, 2, 44100, 0, {3}); int passed = 0;
    const auto attempt = [&](const ElastikOriginalSampleFile& file, WaveWriteStatus status) {
        return write_rendered_wave_file(path, file) == status && !std::filesystem::exists(path);
    };
    auto invalid = s.file; invalid.reader = nullptr; passed += attempt(invalid, WaveWriteStatus::SourceUnavailable);
    invalid = s.file; invalid.lock = nullptr; passed += attempt(invalid, WaveWriteStatus::SourceUnavailable);
    invalid = s.file; invalid.separate_channel_readers = 1; passed += attempt(invalid, WaveWriteStatus::SourceUnavailable);
    invalid = s.file; invalid.known_frames = -1; passed += attempt(invalid, WaveWriteStatus::InvalidInput);
    invalid = s.file; invalid.channel_format = 9; passed += attempt(invalid, WaveWriteStatus::InvalidInput);
    invalid = s.file; invalid.sample_format = 0x14; passed += attempt(invalid, WaveWriteStatus::UnsupportedFormat);
    passed += write_rendered_wave_file(directory.path / "missing" / "file.wav", s.file) == WaveWriteStatus::CannotOpen;
    passed += open_rendered_wave_file(path).status == WaveWriteStatus::CannotOpen;
    s.fail = true; passed += write_rendered_wave_file(path, s.file) == WaveWriteStatus::CannotRead; s.fail = false;
    passed += write_rendered_wave_file(path, s.file) == WaveWriteStatus::Complete;
    const auto good = bytes(path);
    for (std::size_t offset : {0u, 4u, 8u, 12u, 16u, 20u, 22u, 24u, 28u, 32u, 34u, 36u, 40u}) {
        auto b = good; b[offset] ^= 0x7f; save(path, b);
        passed += open_rendered_wave_file(path).status == WaveWriteStatus::UnsupportedFormat;
    }
    auto truncated = good; truncated.pop_back(); save(path, truncated);
    passed += open_rendered_wave_file(path).status == WaveWriteStatus::UnsupportedFormat;
    save(path, std::vector<unsigned char>(43));
    passed += open_rendered_wave_file(path).status == WaveWriteStatus::UnsupportedFormat;
    save(path, good);
    // Reindex an existing physical file into a fresh serialized controller,
    // then verify that usage protects it and eviction unlinks only after release.
    elastik_test::RenderCacheIntegration runtime; WaveCacheFiles files;
    const auto platform = files.platform();
    const auto name = path.u16string();
    std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() - std::chrono::seconds(180));
    RenderCache cache(directory.path.u16string(), runtime, platform, 1024);
    passed += cache.publish(name) && runtime.entries.size() == 1;
    const auto opened = cache.lookup(u"/guard.wav");
    passed += opened && files.path_for(opened) == std::optional<std::u16string>(name);
    passed += cache.retain_path(name) && cache.set_limit(0) && std::filesystem::exists(path) && files.requested_limit() == std::optional<int32_t>(0);
    passed += cache.release_path(name) && cache.prune() && !std::filesystem::exists(path) && runtime.entries.empty();
    std::array<float, 3> left{}, right{}; float* output[]{left.data(), right.data()};
    passed += opened && elastik_original_read_file_channels(opened->file, output, 0, 3) &&
        std::memcmp(left.data(), s.values[0].data(), 12) == 0 && std::memcmp(right.data(), s.values[1].data(), 12) == 0;
    return write(passed) && write(1);
}
bool run(int blocks) {
    if (!blocks) return validation();
    if (blocks < 0 || blocks > 32) return false;
    int h[8]; double rate;
    if (std::fread(h, 4, 8, stdin) != 8 || std::fread(&rate, 8, 1, stdin) != 1) return false;
    const unsigned channels = unsigned(h[0]) & 0x100u ? unsigned(h[0]) & 0xffu : unsigned(h[0]);
    if (channels < 1 || channels > 8 || h[2] < 0 || h[2] > 2 || !h[3] || !h[4] || h[5] != -1 || h[7] != -1) return false;
    std::vector<int> lengths(blocks); if (std::fread(lengths.data(), 4, blocks, stdin) != std::size_t(blocks)) return false;
    for (int n : lengths) if (n < 0 || n > 4096) return false;
    Source source(unsigned(h[1]), unsigned(h[0]), rate, h[2], lengths);
    const auto before = source.values;
    Directory directory; const auto path = directory.path / "render.wav";
    const auto status = write_rendered_wave_file(path, source.file);
    const auto encoded = bytes(path); const auto opened = open_rendered_wave_file(path);
    if (status != WaveWriteStatus::Complete) return false;
    if (!opened.sample) {
        const int fields[]{int(status),int(opened.status),0,0,0,0,0,1};
        return std::fwrite(fields, 4, 8, stdout) == 8 && write(int(encoded.size())) &&
               std::fwrite(encoded.data(), 1, encoded.size(), stdout) == encoded.size();
    }
    const auto& file = *opened.sample->file; const int frames = elastik_original_file_frame_count(&file);
    bool unchanged = true;
    for (unsigned c = 0; c < channels; ++c) unchanged &= before[c].empty() || std::memcmp(before[c].data(), source.values[c].data(), before[c].size()*4) == 0;
    const int fields[]{int(status),int(opened.status),frames,int(file.channel_format),int(file.sample_format),int(file.sample_rate),opened.sample->file_kind,int(unchanged)};
    if (std::fwrite(fields, 4, 8, stdout) != 8 || !write(int(encoded.size())) || std::fwrite(encoded.data(), 1, encoded.size(), stdout) != encoded.size()) return false;
    std::vector<std::vector<float>> pcm(channels, std::vector<float>(std::size_t(frames)+1)); std::vector<float*> outputs;
    for (auto& channel : pcm) outputs.push_back(channel.data());
    if (!elastik_original_read_file_channels(&file, outputs.data(), 0, frames)) return false;
    for (const auto& channel : pcm) if (frames && std::fwrite(channel.data(), 4, std::size_t(frames), stdout) != std::size_t(frames)) return false;
    return true;
}
}
int main() { int count; if (std::fread(&count, 4, 1, stdin) != 1) return 2; return run(count) && std::fflush(stdout) == 0 ? 0 : 2; }
