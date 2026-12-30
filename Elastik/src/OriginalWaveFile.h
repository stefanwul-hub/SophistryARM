#pragma once

#include "OriginalProgramSamples.h"
#include "OriginalRenderCache.h"
#include "OriginalRenderCacheDirectory.h"
#include "OriginalWaveWriter.h"
#include <filesystem>
#include <vector>

namespace elastik_state {

struct RenderedWaveFile {
    WaveWriteStatus status;
    OpenedSample sample;
};

// Metadata-free PCM/float WAVE cache files, bounded below 2 GiB. Writing uses
// the original writer, clipping and conversion. Opening reads the real file,
// validates this cache layout and runs the existing original WAVE parser/PCM
// reader. The owned encoded snapshot remains readable after unlinking its file.
// As in the original parser, cache files with fewer than two PCM bytes cannot
// be reopened (the data chunk is skipped by its legacy scan bound).
WaveWriteStatus write_rendered_wave_file(const std::filesystem::path&, const ElastikOriginalSampleFile&);
RenderedWaveFile open_rendered_wave_file(const std::filesystem::path&);

// Portable filesystem bindings for the serialized cache policy. GN tables,
// index persistence, events and preferences remain host responsibilities.
// File dates and now use the same filesystem-clock time basis.
class WaveCacheFiles {
public:
    explicit WaveCacheFiles(void* preference_context = nullptr,
                           void (*save_limit)(void*, int32_t) = nullptr,
                           void (*save_directory)(void*, std::u16string_view) = nullptr)
        : preference_context_(preference_context), save_limit_(save_limit), save_directory_(save_directory) {}
    RenderCachePlatform platform();
    // The host supplies its resolved Documents/ElastikRenderCache default.
    // Recognition here is limited to this adapter's metadata-free WAVE files,
    // with .wav/.wave extensions. Child enumeration omits symbolic links.
    RenderCacheDirectoryPlatform directory_platform(std::u16string default_directory = {});
    const std::optional<std::u16string>& requested_directory() const noexcept { return requested_directory_; }
    std::optional<std::u16string> path_for(const OpenedSample&) const;
    std::optional<int32_t> requested_limit() const noexcept { return requested_limit_; }

private:
    static std::u16string append(void*, std::u16string_view, std::u16string_view);
    static bool directory(void*, std::u16string_view);
    static bool create_directory(void*, std::u16string_view);
    static bool is_file(void*, std::u16string_view);
    static int32_t size(void*, std::u16string_view);
    static std::optional<double> date(void*, std::u16string_view);
    static bool remove(void*, std::u16string_view);
    static OpenedSample open(void*, std::u16string_view);
    static double now(void*);
    static void preference(void*, int32_t);
    static std::vector<std::u16string> children(void*, std::u16string_view);
    static bool sound_file(void*, std::u16string_view);
    static std::optional<std::u16string> default_directory(void*);
    static void directory_preference(void*, std::u16string_view);
    static bool remove_directory(void*, std::u16string_view);
    static void remove_failed(void*, std::u16string_view);
    void* preference_context_;
    void (*save_limit_)(void*, int32_t);
    void (*save_directory_)(void*, std::u16string_view);
    std::u16string default_directory_;
    std::optional<std::u16string> requested_directory_;
    std::optional<int32_t> requested_limit_;
    struct OpenedPath { std::weak_ptr<ElastikOriginalFileOpenState> sample; std::u16string path; };
    std::vector<OpenedPath> opened_paths_;
};

} // namespace elastik_state
