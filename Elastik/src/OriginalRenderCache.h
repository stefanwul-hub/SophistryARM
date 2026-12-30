#pragma once

#include "OriginalProgramSamples.h"
#include <utility>

namespace elastik_state {

struct RenderCacheFileInfo {
    std::u16string path;
    int32_t bytes = 0;
    std::optional<double> date;
};

// GN dictionaries/list sorting remain runtime boundaries. Sorting may only
// reorder the supplied snapshot, preserving the original tie order.
class RenderCacheRuntime {
public:
    virtual ~RenderCacheRuntime() = default;
    virtual std::optional<RenderCacheFileInfo> get(std::u16string_view key) const = 0;
    virtual void set(std::u16string_view key, RenderCacheFileInfo) = 0;
    virtual void erase(std::u16string_view key) = 0;
    virtual void clear() = 0;
    virtual std::vector<RenderCacheFileInfo> values() const = 0;
    virtual void sort_oldest_first(std::vector<RenderCacheFileInfo>&) const = 0;
    virtual std::optional<int32_t> usage(std::u16string_view path) const = 0;
    virtual void set_usage(std::u16string_view path, int32_t count) = 0;
    virtual void erase_usage(std::u16string_view path) = 0;
};

struct RenderCachePlatform {
    void* context;
    std::u16string (*append_path)(void*, std::u16string_view root, std::u16string_view part);
    bool (*is_directory)(void*, std::u16string_view path);
    bool (*create_directory)(void*, std::u16string_view path);
    bool (*is_file)(void*, std::u16string_view path);
    int32_t (*file_size)(void*, std::u16string_view path);
    std::optional<double> (*file_date)(void*, std::u16string_view path);
    bool (*remove_file)(void*, std::u16string_view path);
    OpenedSample (*open_file)(void*, std::u16string_view path);
    double (*now)(void*);
    void (*store_limit_preference)(void*, int32_t mebibytes);
};

// Serialized ETRenderCacheCtrl policy. The host supplies initialized samples,
// file services, GN dictionary semantics and snapshot/sort order. Callbacks do
// not throw or reenter this controller. OS I/O, locks and persistence are not
// implemented here. A missing file and a failed open both yield an empty handle.
class RenderCache {
public:
    RenderCache(std::u16string root, RenderCacheRuntime& runtime, RenderCachePlatform platform,
                int32_t limit_mebibytes, double accounted_mebibytes = 0.0)
        : root_(std::move(root)), runtime_(runtime), platform_(platform),
          limit_(limit_mebibytes), used_(accounted_mebibytes) {}
    RenderCache(const RenderCache&) = delete;
    RenderCache& operator=(const RenderCache&) = delete;

    std::u16string canonical_key(std::u16string_view path) const;
    bool is_cached_path(std::u16string_view path) const noexcept;
    std::optional<std::u16string> prepare_path(std::u16string_view key);
    std::optional<RenderCacheFileInfo> metadata(std::u16string_view canonical_key) const;
    std::optional<std::u16string> lookup_path(std::u16string_view key);
    OpenedSample lookup(std::u16string_view key);
    bool retain_path(std::u16string_view path);
    bool release_path(std::u16string_view path);
    bool publish(std::u16string_view path);
    bool set_limit(int32_t mebibytes);
    bool prune();
    double metadata_mebibytes() const;
    double accounted_mebibytes() const noexcept { return used_; }
    int32_t limit_mebibytes() const noexcept { return limit_; }

private:
    friend class RenderCacheDirectory;
    bool valid() const noexcept;
    static bool valid_text(std::u16string_view) noexcept;
    std::u16string root_;
    RenderCacheRuntime& runtime_;
    RenderCachePlatform platform_;
    int32_t limit_;
    double used_;
};

} // namespace elastik_state
