#pragma once

#include "RenderCacheIntegration.h"
#include "../src/OriginalWaveFile.h"
#include <atomic>
#include <chrono>

namespace elastik_test {
struct DiskRenderCacheIntegration : RenderCacheIntegration {
    std::filesystem::path directory;
    WaveCacheFiles files;
    RenderCache disk;
    bool written = false;
    bool owns_directory = true;
    static std::filesystem::path temporary_directory() {
        static std::atomic<unsigned> sequence{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto base = std::filesystem::temp_directory_path();
        for (unsigned attempt = 0; attempt < 100; ++attempt) {
            auto path = base / ("elastik-wave-" + std::to_string(stamp) + "-" + std::to_string(sequence++));
            std::error_code error;
            if (std::filesystem::create_directory(path, error)) return path;
        }
        throw std::runtime_error("Cannot create isolated Elastik test directory");
    }
    DiskRenderCacheIntegration() : directory(temporary_directory()), disk(directory.u16string(), *this, files.platform(), 1024) {}
    explicit DiskRenderCacheIntegration(std::filesystem::path existing)
        : directory(std::move(existing)), disk(directory.u16string(), *this, files.platform(), 1024), owns_directory(false) {}
    ~DiskRenderCacheIntegration() { if (owns_directory) { std::error_code error; std::filesystem::remove_all(directory, error); } }
    RenderCache& controller() { return disk; }
    void publish(std::u16string output, const OpenedSample& sample) {
        path = std::move(output);
        written = sample && write_rendered_wave_file(std::filesystem::path(path), *sample->file) == WaveWriteStatus::Complete;
        published = written && disk.publish(path);
    }
    void replace(const OpenedSample& old_sample, const OpenedSample& new_sample) {
        if (const auto old = files.path_for(old_sample)) disk.release_path(*old);
        if (const auto next = files.path_for(new_sample)) disk.retain_path(*next);
    }
    bool selected(const OpenedSample& sample) const {
        return written && published && sample && files.path_for(sample) == std::optional<std::u16string>(path) &&
               usage(path) == std::optional<int32_t>(1) && entries.size() == 1;
    }
};
} // namespace elastik_test
