#pragma once

#include "../src/OriginalRenderJobController.h"

namespace elastik_test {
using namespace elastik_state;

// One owned render result, bound in-memory storage and serialized notification
// delivery. The source fixture outlives this entire synchronous integration.
struct ClassicQueueIntegration {
    struct Table : RenderJobTable {
        std::map<std::u16string, RenderJobPtr, std::less<>> jobs;
        RenderJobPtr get(std::u16string_view key) const override {
            const auto found = jobs.find(key); return found == jobs.end() ? RenderJobPtr{} : found->second;
        }
        void set(std::u16string_view key, RenderJobPtr job) override { jobs[std::u16string(key)] = std::move(job); }
        void erase(std::u16string_view key) override { const auto found = jobs.find(key); if (found != jobs.end()) jobs.erase(found); }
        std::vector<RenderJobPtr> values() const override {
            std::vector<RenderJobPtr> result;
            for (const auto& job : jobs) result.push_back(job.second);
            return result;
        }
        std::optional<std::u16string> first_key() const override {
            return jobs.empty() ? std::nullopt : std::optional<std::u16string>(jobs.begin()->first);
        }
    } queued, active;
    RenderJobController controller;
    MappingSampleBinding mapping;
    ProgramSampleRenderResult result{SampleRenderStatus::InvalidInput, {}};
    OpenedSample cache;
    int executions = 0, publications = 0, notifications = 0, observations = 0, changes = 0;
    bool complete_ok = false;
    ClassicQueueIntegration() : controller(job_services(), queued, active), mapping(mapping_services()) {}
    static ClassicQueueIntegration& self(void* p) { return *static_cast<ClassicQueueIntegration*>(p); }
    static OpenedSample request(void* p, MappingSampleBinding& mapping, std::u16string_view key) {
        return self(p).controller.request(mapping, key);
    }
    static void detach(void* p, MappingSampleBinding& mapping) { self(p).controller.detach(mapping); }
    static OpenedSample lookup(void* p, std::u16string_view) { return self(p).cache; }
    static void observe(void* p, MappingSampleBinding&, bool) { ++self(p).observations; }
    static void replace(void*, MappingSampleBinding&, const OpenedSample&, const OpenedSample&) {}
    static void changed(void* p, MappingSampleBinding&) { ++self(p).changes; }
    static std::u16string canonical(void*, std::u16string_view key) { return std::u16string(key); }
    static std::u16string output_path(void*, std::u16string_view key) { return u"/cache" + std::u16string(key); }
    static void execute(void* p, const RenderJobPtr& job) {
        auto& pipeline = self(p); ++pipeline.executions;
        pipeline.result = render_classic_program_sample(*job->preparation().source.sample->file, job->preparation().plan);
        pipeline.complete_ok = pipeline.controller.complete(job, pipeline.result.sample);
    }
    static void publish(void* p, const RenderJob&, const OpenedSample& result) {
        auto& pipeline = self(p); ++pipeline.publications; pipeline.cache = result;
    }
    static void post_ready(void* p, MappingSampleBinding& mapping) {
        ++self(p).notifications; mapping.notification(u"renderingReady");
    }
    RenderJobServices job_services() { return {this, lookup, canonical, output_path, execute, publish, post_ready}; }
    MappingSampleServices mapping_services() { return {this, request, detach, lookup, observe, replace, changed}; }
};

inline ProgramSampleRenderResult queued_classic_render(ElastikOriginalSampleFile& file, const ProgramSampleRenderPlan& plan) {
    ClassicQueueIntegration pipeline;
    MappingSampleInput input{}; input.prepared.plan = plan;
    input.prepared.source.sample = std::make_shared<ElastikOriginalFileOpenState>();
    input.prepared.source.sample->file = &file;
    input.prepared.render_cache_key = u"/integration-classic";
    input.stop_degree = 360.0f;
    const auto invalid = [] { return ProgramSampleRenderResult{SampleRenderStatus::InvalidInput, {}}; };
    if (!pipeline.mapping.update(input) || !pipeline.mapping.rendering() || pipeline.mapping.active_sample() ||
        pipeline.queued.jobs.size() != 1 || !pipeline.active.jobs.empty() || pipeline.changes != 0) return invalid();
    if (!pipeline.controller.start_pending() || !pipeline.complete_ok || pipeline.mapping.rendering() ||
        pipeline.mapping.active_sample() != pipeline.result.sample || !pipeline.queued.jobs.empty() || !pipeline.active.jobs.empty() ||
        pipeline.executions != 1 || pipeline.publications != 1 || pipeline.notifications != 1 || pipeline.observations != 2 ||
        pipeline.changes != int(bool(pipeline.result.sample))) return invalid();
    if (pipeline.result.sample) {
        const int frames = elastik_original_file_frame_count(pipeline.result.sample->file);
        if (pipeline.mapping.loop_start() != 0 || pipeline.mapping.loop_stop() != frames - 1) return invalid();
        if (!pipeline.mapping.update(input) || pipeline.mapping.active_sample() != pipeline.result.sample ||
            pipeline.executions != 1 || !pipeline.queued.jobs.empty() || !pipeline.active.jobs.empty() || pipeline.changes != 2) return invalid();
    }
    return pipeline.result;
}
} // namespace elastik_test
