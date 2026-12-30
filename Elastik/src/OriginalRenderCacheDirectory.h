#pragma once
#include "OriginalRenderCache.h"

namespace elastik_state {

struct RenderCacheDirectoryPlatform {
    void* context;
    // Original GNPath directory snapshots: valid full paths, in host order.
    // Trees are finite and acyclic. Callbacks do not throw or reenter the cache.
    std::vector<std::u16string> (*children)(void*, std::u16string_view directory);
    bool (*is_sound_file)(void*, std::u16string_view path);
    std::optional<std::u16string> (*default_directory)(void*);
    void (*store_directory_preference)(void*, std::u16string_view path);
    bool (*remove_directory)(void*, std::u16string_view path);
    void (*remove_file_failed)(void*, std::u16string_view path);
};

// Original ETRenderCacheCtrl 0x7ab46/0x7ac0a/0x7ac5c and 0x7afae/0x7b112.
// The index is rebuilt by scanning files; there is no serialized-index read
// in this startup path. Original sound-file recognition and GN directory order
// remain service boundaries. Metadata changes do not clear usage counters.
class RenderCacheDirectory {
public:
    RenderCacheDirectory(RenderCache& cache, RenderCacheDirectoryPlatform platform)
        : cache_(cache), platform_(platform) {}
    bool rebuild();
    bool set_directory(std::optional<std::u16string> path);
    bool clear_unused();
    std::u16string_view path() const noexcept { return cache_.root_; }

private:
    bool valid_scan() const noexcept;
    void scan(std::u16string_view directory);
    void erase_unused(std::u16string_view directory);
    RenderCache& cache_;
    RenderCacheDirectoryPlatform platform_;
};

} // namespace elastik_state
