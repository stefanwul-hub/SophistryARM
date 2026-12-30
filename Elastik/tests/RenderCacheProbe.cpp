#include "../src/OriginalRenderCache.h"
#include "../src/OriginalLegacyPath.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <limits>

namespace {
using namespace elastik_state;
struct Event { int type; std::u16string text; int a = 0, b = 0; double value = 0; };
struct Runtime : RenderCacheRuntime {
    std::vector<std::pair<std::u16string, RenderCacheFileInfo>> entries;
    std::map<std::u16string, int32_t, std::less<>> users;
    int order;
    std::vector<Event>& events;
    Runtime(int mode, std::vector<Event>& trace) : order(mode), events(trace) {}
    std::optional<RenderCacheFileInfo> get(std::u16string_view key) const override {
        for (const auto& entry : entries) if (entry.first == key) return entry.second;
        return std::nullopt;
    }
    void set(std::u16string_view key, RenderCacheFileInfo info) override {
        for (auto& entry : entries) if (entry.first == key) { entry.second = std::move(info); return; }
        entries.emplace_back(key, std::move(info));
    }
    void erase(std::u16string_view key) override {
        entries.erase(std::remove_if(entries.begin(), entries.end(), [key](const auto& entry) { return entry.first == key; }), entries.end());
    }
    void clear() override { entries.clear(); }
    auto ordered() const {
        auto result = entries;
        if (order < 2) std::sort(result.begin(), result.end(), [this](const auto& a, const auto& b) {
            return order ? a.first > b.first : a.first < b.first;
        });
        return result;
    }
    std::vector<RenderCacheFileInfo> values() const override {
        std::vector<RenderCacheFileInfo> result;
        for (const auto& entry : ordered()) result.push_back(entry.second);
        return result;
    }
    void sort_oldest_first(std::vector<RenderCacheFileInfo>& values) const override {
        events.push_back({11, {}, int(values.size()), 0, 0});
        std::stable_sort(values.begin(), values.end(), [](const auto& a, const auto& b) {
            if (!a.date || !b.date) return bool(a.date) && !b.date;
            return *a.date < *b.date;
        });
    }
    std::optional<int32_t> usage(std::u16string_view path) const override {
        const auto found = users.find(path);
        return found == users.end() ? std::nullopt : std::optional<int32_t>(found->second);
    }
    void set_usage(std::u16string_view path, int32_t count) override { users[std::u16string(path)] = count; }
    void erase_usage(std::u16string_view path) override { const auto found = users.find(path); if (found != users.end()) users.erase(found); }
};
struct Sample {
    ElastikOriginalFileOpenState open{}; ElastikOriginalSampleFile file{};
    explicit Sample(int frames) { file.known_frames = frames; file.channel_format = 2; file.sample_rate = 44100; open.file = &file; }
};
struct File { std::u16string path; int32_t bytes, step, flags; double date; OpenedSample sample; };
int32_t increment(int32_t value, int32_t step) {
    const uint32_t bits = static_cast<uint32_t>(value) + static_cast<uint32_t>(step);
    int32_t result; std::memcpy(&result, &bits, 4); return result;
}
struct Fixture {
    std::u16string root;
    double clock;
    std::vector<File> files;
    std::vector<Event> events;
    Runtime runtime;
    RenderCache cache;
    bool directory_exists = false, directory_creation = true;
    Fixture(std::u16string base, int32_t limit, double used, double now, int order, std::vector<File> inputs)
        : root(std::move(base)), clock(now), files(std::move(inputs)), runtime(order, events), cache(root, runtime, platform(), limit, used) {
        for (std::size_t i = 0; i < files.size(); ++i) {
            auto sample = std::make_shared<Sample>(int(513 + i)); files[i].sample = OpenedSample(sample, &sample->open);
        }
    }
    File* file(std::u16string_view path) {
        for (auto& file : files) if (file.path == path) return &file;
        return nullptr;
    }
    int file_id(const OpenedSample& sample) const {
        for (std::size_t i = 0; i < files.size(); ++i) if (sample == files[i].sample) return int(i + 1);
        return 0;
    }
    static Fixture& self(void* p) { return *static_cast<Fixture*>(p); }
    static std::u16string append(void* p, std::u16string_view root, std::u16string_view part) {
        self(p).events.push_back({1, std::u16string(part)});
        std::u16string path(root);
        if ((root.empty() || !original_path::is(root.back(), '/')) && (part.empty() || !original_path::is(part.front(), '/'))) path += u'/';
        path += part; return path;
    }
    static bool is_directory(void* p, std::u16string_view path) {
        auto& f = self(p); f.events.push_back({2, std::u16string(path), int(f.directory_exists)}); return f.directory_exists;
    }
    static bool create_directory(void* p, std::u16string_view path) {
        auto& f = self(p); f.events.push_back({3, std::u16string(path), int(f.directory_creation)}); return f.directory_creation;
    }
    static bool is_file(void* p, std::u16string_view path) {
        auto& f = self(p); const auto file = f.file(path); const bool exists = file && (file->flags & 1);
        f.events.push_back({4, std::u16string(path), int(exists)}); return exists;
    }
    static int32_t size(void* p, std::u16string_view path) {
        auto& f = self(p); auto* file = f.file(path); const int value = file ? file->bytes : 0;
        if (file) file->bytes = increment(file->bytes, file->step);
        f.events.push_back({5, std::u16string(path), value}); return value;
    }
    static std::optional<double> date(void* p, std::u16string_view path) {
        auto& f = self(p); const auto file = f.file(path); const bool present = file && (file->flags & 8);
        const double value = present ? file->date : 0;
        f.events.push_back({6, std::u16string(path), int(present), 0, value});
        return present ? std::optional<double>(value) : std::nullopt;
    }
    static bool remove(void* p, std::u16string_view path) {
        auto& f = self(p); auto* file = f.file(path); const bool success = file && (file->flags & 2);
        if (success) file->flags &= ~1;
        f.events.push_back({7, std::u16string(path), int(success)}); return success;
    }
    static OpenedSample open(void* p, std::u16string_view path) {
        auto& f = self(p); const auto file = f.file(path); const auto sample = file && (file->flags & 4) ? file->sample : OpenedSample{};
        f.events.push_back({8, std::u16string(path), f.file_id(sample)}); return sample;
    }
    static double now(void* p) {
        auto& f = self(p); f.events.push_back({9, {}, 0, 0, f.clock}); return f.clock;
    }
    static void preference(void* p, int32_t limit) { self(p).events.push_back({10, {}, limit}); }
    RenderCachePlatform platform() { return {this, append, is_directory, create_directory, is_file, size, date, remove, open, now, preference}; }
};
template<class T> bool write(T value) { return std::fwrite(&value, sizeof(value), 1, stdout) == 1; }
bool text(std::u16string_view value) {
    return write(int(value.size())) && (value.empty() || std::fwrite(value.data(), 2, value.size(), stdout) == value.size());
}
bool text(const std::optional<std::u16string>& value) { return value ? text(std::u16string_view(*value)) : write(-1); }
bool snapshot(const Fixture& f) {
    if (!write(f.cache.accounted_mebibytes()) || !write(f.cache.metadata_mebibytes()) || !write(f.cache.limit_mebibytes()) || !write(f.clock)) return false;
    const auto entries = f.runtime.ordered(); if (!write(int(entries.size()))) return false;
    for (const auto& entry : entries) {
        const auto& info = entry.second;
        if (!text(std::u16string_view(entry.first)) || !text(std::u16string_view(info.path)) || !write(info.bytes) ||
            !write(int(bool(info.date))) || !write(info.date.value_or(0.0))) return false;
    }
    for (const auto& file : f.files) {
        const auto count = f.runtime.usage(file.path);
        if (!write(int(bool(count))) || !write(count.value_or(0))) return false;
    }
    for (const auto& file : f.files) if (!write(file.bytes) || !write(file.step) || !write(file.flags) || !write(file.date)) return false;
    if (!write(int(f.events.size()))) return false;
    for (const auto& e : f.events) if (!write(e.type) || !text(std::u16string_view(e.text)) || !write(e.a) || !write(e.b) || !write(e.value)) return false;
    return true;
}
bool validation() {
    Fixture f(u"/cache", 100, 0.0, 1000, 0, {}); RenderCache bad(u"/cache", f.runtime, {}, 100);
    int passed = 0;
    passed += !bad.publish(u"/cache/A"); passed += !bad.set_limit(0); passed += !bad.prune(); passed += !bad.lookup(u"/A");
    passed += !bad.prepare_path(u"/A"); passed += !bad.retain_path(u"/cache/A"); passed += !bad.release_path(u"/cache/A"); passed += !bad.metadata(u"/A");
    const std::u16string invalid(u"a\0b", 3);
    passed += !f.cache.publish(invalid); passed += !f.cache.lookup(invalid); passed += !f.cache.prepare_path(invalid);
    passed += !f.cache.retain_path(invalid); passed += !f.cache.release_path(invalid); passed += !f.cache.metadata(invalid);
    RenderCache invalid_root(invalid, f.runtime, f.platform(), 100);
    passed += !invalid_root.prune(); passed += !invalid_root.set_limit(0);
    return write(passed) && write(int(f.runtime.entries.empty() && f.runtime.users.empty() && f.events.empty() &&
        f.cache.accounted_mebibytes() == 0.0 && f.cache.limit_mebibytes() == 100 && bad.limit_mebibytes() == 100 && invalid_root.limit_mebibytes() == 100));
}
bool read_text(std::u16string& value) {
    int length; if (std::fread(&length, 4, 1, stdin) != 1 || length < 0 || length > 4096) return false;
    value.resize(length); return length == 0 || std::fread(value.data(), 2, length, stdin) == std::size_t(length);
}
bool run(int count) {
    if (count == 0) return validation();
    if (count < 0 || count > 128) return false;
    std::u16string root; int32_t limit; double used, now; int order, file_count;
    if (!read_text(root) || std::fread(&limit, 4, 1, stdin) != 1 || std::fread(&used, 8, 1, stdin) != 1 ||
        std::fread(&now, 8, 1, stdin) != 1 || std::fread(&order, 4, 1, stdin) != 1 || std::fread(&file_count, 4, 1, stdin) != 1 ||
        order < 0 || order > 2 || file_count < 1 || file_count > 16) return false;
    std::vector<File> files;
    for (int i = 0; i < file_count; ++i) {
        File file{};
        if (!read_text(file.path) || std::fread(&file.bytes, 4, 1, stdin) != 1 || std::fread(&file.step, 4, 1, stdin) != 1 ||
            std::fread(&file.flags, 4, 1, stdin) != 1 || std::fread(&file.date, 8, 1, stdin) != 1) return false;
        files.push_back(std::move(file));
    }
    Fixture f(std::move(root), limit, used, now, order, std::move(files)); if (!write(0) || !snapshot(f)) return false;
    for (int i = 0; i < count; ++i) {
        int a[4]; double value; std::u16string key;
        if (std::fread(a, 4, 4, stdin) != 4 || std::fread(&value, 8, 1, stdin) != 1 || !read_text(key)) return false;
        if ((a[0] == 0 || a[0] == 5 || a[0] == 6 || a[0] == 10 || a[0] == 12) && (a[1] < 1 || a[1] > file_count)) return false;
        if (a[0] == 0) { if (!write(1) || !write(int(f.cache.publish(f.files[a[1]-1].path)))) return false; }
        else if (a[0] == 1) { if (!write(1) || !write(int(f.cache.set_limit(a[1])))) return false; }
        else if (a[0] == 2) { if (!write(1) || !write(int(f.cache.prune()))) return false; }
        else if (a[0] == 3) { if (!write(1) || !write(f.file_id(f.cache.lookup(key)))) return false; }
        else if (a[0] == 4) { if (!write(2) || !text(f.cache.lookup_path(key))) return false; }
        else if (a[0] == 5) { if (!write(1) || !write(int(f.cache.retain_path(f.files[a[1]-1].path)))) return false; }
        else if (a[0] == 6) { if (!write(1) || !write(int(f.cache.release_path(f.files[a[1]-1].path)))) return false; }
        else if (a[0] == 7) {
            f.directory_exists = bool(a[1]); f.directory_creation = bool(a[2]);
            if (!write(2) || !text(f.cache.prepare_path(key))) return false;
        } else if (a[0] == 8) { if (!write(2) || !text(std::u16string_view(f.cache.canonical_key(key)))) return false; }
        else if (a[0] == 9) { if (!write(1) || !write(int(f.cache.is_cached_path(key)))) return false; }
        else if (a[0] == 10) { auto& file = f.files[a[1]-1]; file.flags = a[2]; file.bytes = a[3]; file.date = value; if (!write(0)) return false; }
        else if (a[0] == 11) { f.clock = value; if (!write(0)) return false; }
        else if (a[0] == 12) { f.runtime.set_usage(f.files[a[1]-1].path, a[2]); if (!write(0)) return false; }
        else return false;
        if (!snapshot(f)) return false;
    }
    return true;
}
} // namespace
int main() { int count; if (std::fread(&count, 4, 1, stdin) != 1) return 2; return run(count) && std::fflush(stdout) == 0 ? 0 : 2; }
