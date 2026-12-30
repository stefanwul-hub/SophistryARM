#pragma once

#include "../src/OriginalRenderCache.h"
#include <algorithm>

namespace elastik_test {
using namespace elastik_state;

// File and GN services for the synchronous one-job classic integration.
// Publication exposes owned PCM through a simulated cache file; no disk I/O.
struct RenderCacheIntegration : RenderCacheRuntime {
    std::map<std::u16string, RenderCacheFileInfo, std::less<>> entries;
    std::map<std::u16string, int32_t, std::less<>> users;
    OpenedSample file;
    std::u16string path;
    bool exists = false, published = false;
    RenderCache index;
    RenderCacheIntegration() : index(u"/cache", *this, platform(), 1024) {}
    std::optional<RenderCacheFileInfo> get(std::u16string_view key) const override {
        const auto found = entries.find(key); return found == entries.end() ? std::nullopt : std::optional<RenderCacheFileInfo>(found->second);
    }
    void set(std::u16string_view key, RenderCacheFileInfo info) override { entries[std::u16string(key)] = std::move(info); }
    void erase(std::u16string_view key) override { const auto found = entries.find(key); if (found != entries.end()) entries.erase(found); }
    void clear() override { entries.clear(); }
    std::vector<RenderCacheFileInfo> values() const override {
        std::vector<RenderCacheFileInfo> result; for (const auto& entry : entries) result.push_back(entry.second); return result;
    }
    void sort_oldest_first(std::vector<RenderCacheFileInfo>& info) const override {
        std::stable_sort(info.begin(), info.end(), [](const auto& a, const auto& b) {
            if (!a.date || !b.date) return bool(a.date) && !b.date;
            return *a.date < *b.date;
        });
    }
    std::optional<int32_t> usage(std::u16string_view name) const override {
        const auto found = users.find(name); return found == users.end() ? std::nullopt : std::optional<int32_t>(found->second);
    }
    void set_usage(std::u16string_view name, int32_t count) override { users[std::u16string(name)] = count; }
    void erase_usage(std::u16string_view name) override { const auto found = users.find(name); if (found != users.end()) users.erase(found); }
    static RenderCacheIntegration& self(void* p) { return *static_cast<RenderCacheIntegration*>(p); }
    static std::u16string append(void*, std::u16string_view root, std::u16string_view part) {
        return std::u16string(root) + u"/" + std::u16string(part);
    }
    static bool directory(void*, std::u16string_view) { return true; }
    static bool is_file(void* p, std::u16string_view name) { return self(p).exists && name == self(p).path; }
    static int32_t size(void* p, std::u16string_view) {
        const auto& file = self(p).file;
        return file ? static_cast<int32_t>(int64_t(elastik_original_file_frame_count(file->file)) * file->file->channel_format * 4) : 0;
    }
    static std::optional<double> date(void*, std::u16string_view) { return 0.0; }
    static bool remove(void* p, std::u16string_view) { self(p).exists = false; return true; }
    static OpenedSample open(void* p, std::u16string_view name) { return is_file(p, name) ? self(p).file : OpenedSample{}; }
    static double now(void*) { return 1000.0; }
    static void preference(void*, int32_t) {}
    RenderCachePlatform platform() { return {this, append, directory, directory, is_file, size, date, remove, open, now, preference}; }
    RenderCache& controller() { return index; }
    void publish(std::u16string output, const OpenedSample& sample) {
        path = std::move(output); file = sample; exists = bool(file); published = index.publish(path);
    }
    void replace(const OpenedSample& old_sample, const OpenedSample& new_sample) {
        if (old_sample && old_sample == file) index.release_path(path);
        if (new_sample && new_sample == file) index.retain_path(path);
    }
    bool selected(const OpenedSample& sample) const {
        return published && file == sample && usage(path) == std::optional<int32_t>(1) && entries.size() == 1;
    }
};
} // namespace elastik_test
