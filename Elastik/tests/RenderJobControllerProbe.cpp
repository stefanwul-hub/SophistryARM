#include "../src/OriginalRenderJobController.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>

namespace {
using namespace elastik_state;
struct Table : RenderJobTable {
    std::vector<std::pair<std::u16string, RenderJobPtr>> entries;
    int order;
    explicit Table(int mode) : order(mode) {}
    RenderJobPtr get(std::u16string_view key) const override {
        for (const auto& entry : entries) if (entry.first == key) return entry.second;
        return {};
    }
    void set(std::u16string_view key, RenderJobPtr job) override {
        for (auto& entry : entries) if (entry.first == key) { entry.second = std::move(job); return; }
        entries.emplace_back(key, std::move(job));
    }
    void erase(std::u16string_view key) override {
        entries.erase(std::remove_if(entries.begin(), entries.end(), [key](const auto& entry) {
            return entry.first == key;
        }), entries.end());
    }
    std::vector<RenderJobPtr> values() const override {
        auto ordered = entries;
        if (order < 2) std::sort(ordered.begin(), ordered.end(), [this](const auto& a, const auto& b) {
            return order ? a.first > b.first : a.first < b.first;
        });
        std::vector<RenderJobPtr> result;
        for (const auto& entry : ordered) result.push_back(entry.second);
        return result;
    }
    std::optional<std::u16string> first_key() const override {
        const auto jobs = values();
        return jobs.empty() ? std::nullopt : std::optional<std::u16string>(jobs.front()->key());
    }
};
struct Sample {
    ElastikOriginalFileOpenState open{};
    ElastikOriginalSampleFile file{};
    explicit Sample(int frames) {
        file.known_frames = frames; file.channel_format = 2; file.sample_rate = 44100; open.file = &file;
    }
};
struct Fixture {
    std::array<OpenedSample, 5> samples{};
    std::array<std::unique_ptr<MappingSampleBinding>, 3> mappings;
    Table queued, active;
    RenderJobController controller;
    std::map<int, int> ready;
    std::vector<std::array<int, 5>> events;
    explicit Fixture(int order) : queued(order), active(order), controller(job_services(), queued, active) {
        constexpr int frames[]{0, 513, 1024, 1, 0};
        for (int id = 1; id <= 4; ++id) {
            auto sample = std::make_shared<Sample>(frames[id]); samples[id] = OpenedSample(sample, &sample->open);
        }
        for (auto& mapping : mappings) mapping = std::make_unique<MappingSampleBinding>(mapping_services());
    }
    static std::u16string key(int id) { return id == 1 ? u"/A" : id == 2 ? u"/B" : u""; }
    static int key_id(std::u16string_view text) { return text == u"/A" ? 1 : text == u"/B" ? 2 : 3; }
    int file_id(const OpenedSample& sample) const {
        for (int id = 1; id <= 4; ++id) if (sample == samples[id]) return id;
        return 0;
    }
    int mapping_id(const MappingSampleBinding& mapping) const {
        for (int id = 1; id <= 3; ++id) if (mappings[id - 1].get() == &mapping) return id;
        return 0;
    }
    static Fixture& fixture(void* c) { return *static_cast<Fixture*>(c); }
    static OpenedSample request(void* c, MappingSampleBinding& mapping, std::u16string_view key) {
        return fixture(c).controller.request(mapping, key);
    }
    static void detach(void* c, MappingSampleBinding& mapping) { fixture(c).controller.detach(mapping); }
    static OpenedSample lookup(void* c, std::u16string_view key) {
        auto& self = fixture(c); const int id = key_id(key), file = self.ready[id];
        self.events.push_back({3, 0, id, file, 0}); return self.samples[file];
    }
    static void observe(void* c, MappingSampleBinding& mapping, bool enabled) {
        auto& self = fixture(c); self.events.push_back({4, self.mapping_id(mapping), int(enabled), 0, 0});
    }
    static void replace(void* c, MappingSampleBinding& mapping, const OpenedSample& old_sample, const OpenedSample& new_sample) {
        auto& self = fixture(c); self.events.push_back({5, self.mapping_id(mapping), self.file_id(old_sample), self.file_id(new_sample), 0});
    }
    static void changed(void* c, MappingSampleBinding& mapping) {
        auto& self = fixture(c); self.events.push_back({6, self.mapping_id(mapping), self.file_id(mapping.active_sample()), 0, 0});
    }
    static std::u16string canonical(void* c, std::u16string_view key) {
        fixture(c).events.push_back({11, 0, key_id(key), 0, 0}); return std::u16string(key);
    }
    static std::u16string output_path(void* c, std::u16string_view key) {
        fixture(c).events.push_back({7, 0, key_id(key), 0, 0}); return u"/cache" + std::u16string(key);
    }
    static void execute(void* c, const RenderJobPtr& job) {
        auto& self = fixture(c);
        self.events.push_back({8, 0, key_id(job->key()), self.file_id(job->preparation().source.sample), int(job->observers().size())});
    }
    static void publish(void* c, const RenderJob& job, const OpenedSample& result) {
        auto& self = fixture(c); const int key = key_id(job.key()), file = self.file_id(result);
        self.ready[key] = file; self.events.push_back({9, 0, key, file, 0});
    }
    static void post_ready(void* c, MappingSampleBinding& mapping) {
        auto& self = fixture(c); self.events.push_back({10, self.mapping_id(mapping), 0, 0, 0});
        mapping.notification(u"renderingReady");
    }
    MappingSampleServices mapping_services() { return {this, request, detach, lookup, observe, replace, changed}; }
    RenderJobServices job_services() { return {this, lookup, canonical, output_path, execute, publish, post_ready}; }
    bool update(int id, bool render, int key_id, int source, float first, float last) {
        MappingSampleInput input{};
        input.prepared.plan.kind = render ? SampleTransformKind::Render : SampleTransformKind::Direct;
        input.prepared.source.sample = samples[source];
        if (key_id) input.prepared.render_cache_key = key(key_id);
        input.start_degree = first; input.stop_degree = last;
        return mappings[id - 1]->update(std::move(input));
    }
};
template<class T> bool write(T value) { return std::fwrite(&value, sizeof(value), 1, stdout) == 1; }
bool table_snapshot(const Table& table, const Fixture& fixture) {
    const auto jobs = table.values(); if (!write(int(jobs.size()))) return false;
    for (const auto& job : jobs) {
        if (!write(Fixture::key_id(job->key())) || !write(fixture.file_id(job->preparation().source.sample)) ||
            !write(int(job->observers().size()))) return false;
        for (auto* mapping : job->observers()) if (!write(fixture.mapping_id(*mapping))) return false;
    }
    return true;
}
bool snapshot(const Fixture& fixture) {
    for (const auto& mapping : fixture.mappings) {
        const int fields[]{int(mapping->rendering()), fixture.file_id(mapping->active_sample()),
                           mapping->loop_start(), mapping->loop_stop(),
                           mapping->cached_key() ? Fixture::key_id(*mapping->cached_key()) : 0};
        if (std::fwrite(fields, sizeof(int), 5, stdout) != 5) return false;
    }
    return table_snapshot(fixture.queued, fixture) && table_snapshot(fixture.active, fixture) &&
        write(int(fixture.events.size())) && (fixture.events.empty() ||
        std::fwrite(fixture.events.data(), sizeof(std::array<int, 5>), fixture.events.size(), stdout) == fixture.events.size());
}
bool validation() {
    Fixture fixture(0); auto& mapping = *fixture.mappings[0]; int passed = 0;
    Table queued(0), active(0); RenderJobController bad({}, queued, active);
    passed += !bad.start_pending(); passed += !bad.detach(mapping); passed += !bad.request(mapping, u"/A");
    RenderJobController alias(fixture.job_services(), queued, queued);
    passed += !alias.start_pending(); passed += !alias.request(mapping, u"/A");
    passed += !fixture.controller.complete({}, {});
    if (!fixture.update(1, true, 1, 1, 0, 0)) return false;
    const auto job = fixture.queued.get(u"/A"); const auto before_events = fixture.events;
    passed += !fixture.controller.complete(job, fixture.samples[2]);
    bool preserved = fixture.queued.get(u"/A") == job && fixture.events == before_events;
    if (!fixture.controller.start_pending()) return false;
    RenderJobController foreign(fixture.job_services(), queued, active);
    const auto events = fixture.events;
    passed += !foreign.complete(job, fixture.samples[2]);
    preserved &= fixture.active.get(u"/A") == job && fixture.events == events;
    if (!fixture.controller.complete(job, fixture.samples[2])) return false;
    passed += !fixture.controller.complete(job, fixture.samples[2]);
    return write(passed) && write(int(preserved));
}
bool run(int count, int order) {
    if (count == 0) return validation();
    if (count < 0 || count > 128 || order < 0 || order > 2) return false;
    Fixture fixture(order); if (!snapshot(fixture)) return false;
    for (int i = 0; i < count; ++i) {
        int a[5]; float angles[2];
        if (std::fread(a, sizeof(int), 5, stdin) != 5 || std::fread(angles, sizeof(float), 2, stdin) != 2) return false;
        if (a[0] == 0) {
            if (a[1] < 1 || a[1] > 3 || a[2] < 0 || a[2] > 1 || a[3] < 0 || a[3] > 3 || a[4] < 0 || a[4] > 4) return false;
            if (!fixture.update(a[1], bool(a[2]), a[3], a[4], angles[0], angles[1])) return false;
        } else if (a[0] == 1) {
            if (!fixture.controller.start_pending()) return false;
        } else if (a[0] == 2) {
            if (a[1] < 1 || a[1] > 3 || a[2] < 0 || a[2] > 4) return false;
            if (const auto job = fixture.active.get(Fixture::key(a[1])))
                if (!fixture.controller.complete(job, fixture.samples[a[2]])) return false;
        } else if (a[0] == 3) {
            if (a[1] < 1 || a[1] > 3 || a[2] < 0 || a[2] > 4) return false;
            fixture.ready[a[1]] = a[2];
        } else if (a[0] == 4) {
            if (a[1] < 1 || a[1] > 3) return false;
            fixture.ready.erase(a[1]);
        } else if (a[0] == 5 || a[0] == 6) {
            if (a[1] < 1 || a[1] > 3 || a[2] < 0 || a[2] > 1) return false;
            auto& mapping = *fixture.mappings[a[1] - 1];
            if (!(a[0] == 5 ? mapping.set_rendering(bool(a[2])) : mapping.notification(a[2] ? u"renderingReady" : u"other"))) return false;
        } else return false;
        if (!snapshot(fixture)) return false;
    }
    return true;
}
} // namespace
int main() {
    int header[2];
    if (std::fread(header, sizeof(int), 2, stdin) != 2) return 2;
    return run(header[0], header[1]) && std::fflush(stdout) == 0 ? 0 : 2;
}
