#pragma once

#include "../src/OriginalRenderJobController.h"
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
#include "../src/MappingFileRuntime.h"
#endif
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
#include "../src/RenderWorkers.h"
#include <chrono>
#endif
#ifdef ELASTIK_NOTIFICATION_INTEGRATION
#include "../src/OriginalNotifications.h"
#include <thread>
#endif
#ifdef ELASTIK_DISK_CACHE_INTEGRATION
#include "DiskRenderCacheIntegration.h"
#elif defined(ELASTIK_RENDER_CACHE_INTEGRATION)
#include "RenderCacheIntegration.h"
#endif

namespace elastik_test {
using namespace elastik_state;

// One owned render result and owner-thread notification delivery. Optional
// persistent workers use completion signals; the source outlives the fixture.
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
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
    SampleClientRegistry file_registry;
    MappingFileRuntime file_runtime{file_registry,file_hooks()};
    bool file_error=false;
    int file_closes=0;
    static bool file_cached(void* p,const OpenedSample& sample){auto& s=self(p);
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
        auto guard=s.lock_cache();
#endif
        const auto path=s.cache.files.path_for(sample);
        return path&&s.cache.controller().is_cached_path(*path);}
    static void file_usage(void* p,int op,const OpenedSample& sample){auto& s=self(p);
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
        auto guard=s.lock_cache();
#endif
        const auto path=s.cache.files.path_for(sample);
        s.file_error|=!path||(op==1?!s.cache.controller().retain_path(*path):!s.cache.controller().release_path(*path));}
    static void file_close(void* p,const OpenedSample& sample){auto& s=self(p);s.file_error|=!sample;++s.file_closes;}
    MappingFileHooks file_hooks(){return {this,file_cached,file_usage,file_close,nullptr};}
    ~ClassicQueueIntegration(){
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
        if(worker_runtime){worker_runtime->request_stop();worker_runtime->join();}
#endif
        file_runtime.replace({}); // Cache hooks still alive.
    }
#endif
    RenderJobController controller;
    MappingSampleBinding mapping;
    ProgramSampleRenderResult result{SampleRenderStatus::InvalidInput, {}};
#ifdef ELASTIK_DISK_CACHE_INTEGRATION
    DiskRenderCacheIntegration cache;
#elif defined(ELASTIK_RENDER_CACHE_INTEGRATION)
    RenderCacheIntegration cache;
#else
    OpenedSample cache;
#endif
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
    std::atomic<int> executions{0},publications{0},notifications{0};
    std::recursive_mutex cache_mutex;
    std::mutex completion_mutex;
    std::condition_variable completion_cv;
    std::atomic<bool> complete_returned{false};
    std::unique_ptr<RenderWorkers> worker_runtime;
    std::unique_lock<std::recursive_mutex> lock_cache(){return std::unique_lock<std::recursive_mutex>(cache_mutex);}
    bool start_workers_and_wait(){
        worker_runtime=std::make_unique<RenderWorkers>(notification_threads,controller);
        if(!worker_runtime->start(2))return false;
        std::unique_lock<std::mutex> guard(completion_mutex);
        return completion_cv.wait_for(guard,std::chrono::seconds(30),[this]{return complete_returned.load();});
    }
#else
    int executions=0,publications=0,notifications=0;
#endif
    int observations=0,changes=0;
    bool complete_ok = false;
#ifdef ELASTIK_NOTIFICATION_INTEGRATION
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
    NotificationThreads notification_threads{notification_services(),this,notification_wake};
    NotificationThreadAttachment notification_owner=notification_threads.attach_current(true);
    std::shared_ptr<NotificationCenter> notification_center=notification_threads.current_center();
    DistributedNotifications notification_hub{notification_threads.distributed_services()};
#else
    std::shared_ptr<NotificationCenter> notification_center = std::make_shared<NotificationCenter>(notification_services());
    DistributedNotifications notification_hub{distributed_services()};
#endif
    std::thread::id owner_thread = std::this_thread::get_id();
    int notification_deliveries=0;
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
    std::atomic<int> notification_wakes{0},notification_warnings{0};
#else
    int notification_wakes=0,notification_warnings=0;
#endif
    bool notification_error = false;
    static bool notification_valid(void* p, NotificationIdentity id) { return id == reinterpret_cast<NotificationIdentity>(&self(p).mapping); }
    static void notification_deliver(void* p, NotificationIdentity id, const Notification& n) {
        auto& pipeline = self(p); ++pipeline.notification_deliveries;
        if (id != reinterpret_cast<NotificationIdentity>(&pipeline.mapping) || std::this_thread::get_id() != pipeline.owner_thread) {
            pipeline.notification_error = true; return;
        }
        pipeline.mapping.notification(n.name);
    }
    static void notification_warning(void* p, NotificationDiagnostic) { ++self(p).notification_warnings; }
    static std::vector<std::shared_ptr<NotificationCenter>> notification_centers(void* p) { return {self(p).notification_center}; }
    static bool notification_main(void* p) { return std::this_thread::get_id() == self(p).owner_thread; }
    static void notification_wake(void* p) { ++self(p).notification_wakes;
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
        std::lock_guard<std::mutex> guard(self(p).completion_mutex);self(p).completion_cv.notify_all();
#endif
    }
    NotificationServices notification_services() { return {this,notification_valid,notification_deliver,notification_warning}; }
    DistributedNotificationServices distributed_services() { return {this,notification_centers,notification_main,notification_wake,notification_warning}; }
#endif
    ClassicQueueIntegration() : controller(job_services(), queued, active), mapping(mapping_services()) {}
#ifdef ELASTIK_RESTART_CACHE_INTEGRATION
    explicit ClassicQueueIntegration(const std::filesystem::path& existing)
        : controller(job_services(), queued, active), mapping(mapping_services()), cache(existing) {}
#endif
    static ClassicQueueIntegration& self(void* p) { return *static_cast<ClassicQueueIntegration*>(p); }
    static OpenedSample request(void* p, MappingSampleBinding& mapping, std::u16string_view key) {
        return self(p).controller.request(mapping, key);
    }
    static void detach(void* p, MappingSampleBinding& mapping) { self(p).controller.detach(mapping); }
    static OpenedSample lookup(void* p, std::u16string_view key) {
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
        auto guard=self(p).lock_cache();
#endif
#ifdef ELASTIK_RENDER_CACHE_INTEGRATION
        return self(p).cache.controller().lookup(key);
#else
        (void)key; return self(p).cache;
#endif
    }
    static void observe(void* p, MappingSampleBinding& mapping, bool enabled) {
        ++self(p).observations;
#ifdef ELASTIK_NOTIFICATION_INTEGRATION
        const auto id = reinterpret_cast<NotificationIdentity>(&mapping);
        if (enabled) self(p).notification_center->observe(id,u"renderingReady",id);
        else self(p).notification_center->remove(id,u"renderingReady",id);
#else
        (void)mapping; (void)enabled;
#endif
    }
    static void replace(void* p, MappingSampleBinding&, const OpenedSample& old_sample, const OpenedSample& new_sample) {
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
        (void)old_sample;self(p).file_error|=!self(p).file_runtime.replace(new_sample);
#elif defined(ELASTIK_RENDER_CACHE_INTEGRATION)
        self(p).cache.replace(old_sample, new_sample);
#else
        (void)p; (void)old_sample; (void)new_sample;
#endif
    }
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
    static void prepare_clients(void* p,MappingSampleBinding&,int first,int last){self(p).file_error|=!self(p).file_runtime.adjust(first,last);}
#endif
    static void changed(void* p, MappingSampleBinding& mapping) {
        ++self(p).changes;
#ifdef ELASTIK_NOTIFICATION_INTEGRATION
        self(p).notification_center->post(u"KeyMappingHasUpdatedSoundFile",{reinterpret_cast<NotificationIdentity>(&mapping),{}});
#else
        (void)mapping;
#endif
    }
    static std::u16string canonical(void* p, std::u16string_view key) {
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
        auto guard=self(p).lock_cache();
#endif
#ifdef ELASTIK_RENDER_CACHE_INTEGRATION
        return self(p).cache.controller().canonical_key(key);
#else
        (void)p; return std::u16string(key);
#endif
    }
    static std::u16string output_path(void* p, std::u16string_view key) {
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
        auto guard=self(p).lock_cache();
#endif
#ifdef ELASTIK_RENDER_CACHE_INTEGRATION
        return self(p).cache.controller().prepare_path(key).value_or(u"");
#else
        (void)p; return u"/cache" + std::u16string(key);
#endif
    }
    static void execute(void* p, const RenderJobPtr& job) {
        auto& pipeline = self(p); ++pipeline.executions;
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
        pipeline.result=render_classic_program_sample(*job->preparation().source.sample->file,job->preparation().plan);
        pipeline.complete_ok=pipeline.controller.complete(job,pipeline.result.sample);
        pipeline.complete_returned=true;
        std::lock_guard<std::mutex> guard(pipeline.completion_mutex);pipeline.completion_cv.notify_all();
#elif defined(ELASTIK_NOTIFICATION_INTEGRATION)
        std::thread worker([&pipeline,job] {
            pipeline.result = render_classic_program_sample(*job->preparation().source.sample->file, job->preparation().plan);
            pipeline.complete_ok = pipeline.controller.complete(job, pipeline.result.sample);
        });
        worker.join(); // Test barrier; mapping notifications still await owner drain.
#else
        pipeline.result = render_classic_program_sample(*job->preparation().source.sample->file, job->preparation().plan);
        pipeline.complete_ok = pipeline.controller.complete(job, pipeline.result.sample);
#endif
    }
    static void publish(void* p, const RenderJob& job, const OpenedSample& result) {
        auto& pipeline = self(p); ++pipeline.publications;
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
        auto guard=pipeline.lock_cache();
#endif
#ifdef ELASTIK_RENDER_CACHE_INTEGRATION
        pipeline.cache.publish(job.output_path(), result);
#else
        (void)job; pipeline.cache = result;
#endif
    }
    static void post_ready(void* p, MappingSampleBinding& mapping) {
        ++self(p).notifications;
#ifdef ELASTIK_NOTIFICATION_INTEGRATION
        self(p).notification_hub.post(u"renderingReady",{reinterpret_cast<NotificationIdentity>(&mapping),{}});
#else
        mapping.notification(u"renderingReady");
#endif
    }
    RenderJobServices job_services() { return {this, lookup, canonical, output_path, execute, publish, post_ready}; }
    MappingSampleServices mapping_services() { return {this, request, detach, lookup, observe, replace, changed
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
        ,prepare_clients
#endif
    }; }
};

inline ProgramSampleRenderResult queued_classic_render(ElastikOriginalSampleFile& file, const ProgramSampleRenderPlan& plan
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
    ,void* playback_context=nullptr,bool(*playback)(void*,MappingFileRuntime&,const MappingSampleBinding&)=nullptr
#endif
) {
    ClassicQueueIntegration pipeline;
    MappingSampleInput input{}; input.prepared.plan = plan;
    input.prepared.source.sample = std::make_shared<ElastikOriginalFileOpenState>();
    input.prepared.source.sample->file = &file;
    input.prepared.render_cache_key = u"/integration-classic";
#ifdef ELASTIK_RESTART_CACHE_INTEGRATION
    input.prepared.render_cache_key = u"/integration-classic.WAV";
#endif
    input.stop_degree = 360.0f;
    const auto invalid = [] { return ProgramSampleRenderResult{SampleRenderStatus::InvalidInput, {}}; };
    if (!pipeline.mapping.update(input) || !pipeline.mapping.rendering() || pipeline.mapping.active_sample() ||
        pipeline.queued.jobs.size() != 1 || !pipeline.active.jobs.empty() || pipeline.changes != 0) return invalid();
    const auto selected = [&pipeline] {
#ifdef ELASTIK_DISK_CACHE_INTEGRATION
        return pipeline.result.sample ? pipeline.cache.selected(pipeline.mapping.active_sample()) : !pipeline.mapping.active_sample();
#else
        return pipeline.mapping.active_sample() == pipeline.result.sample;
#endif
    };
#ifdef ELASTIK_WORKER_RUNTIME_INTEGRATION
    const bool started=pipeline.start_workers_and_wait();
    if(!pipeline.worker_runtime||pipeline.worker_runtime->failed()||pipeline.worker_runtime->running()!=2||pipeline.notification_threads.attached_count()!=3)return invalid();
#else
    const bool started = pipeline.controller.start_pending();
#endif
#ifdef ELASTIK_NOTIFICATION_INTEGRATION
    if (!started || !pipeline.mapping.rendering() || pipeline.mapping.active_sample() ||
        pipeline.notification_center->queued_notifications().size() != 1 || pipeline.notification_deliveries != 0 ||
        !pipeline.notification_center->fire_queued() || pipeline.notification_center->has_queued() ||
        pipeline.notification_deliveries != 1 || pipeline.notification_wakes != 1 || pipeline.notification_warnings ||
        pipeline.notification_error || !pipeline.notification_center->observer_records().empty()) return invalid();
#endif
    if (!started || !pipeline.complete_ok || pipeline.mapping.rendering() ||
        !selected() || !pipeline.queued.jobs.empty() || !pipeline.active.jobs.empty() ||
        pipeline.executions != 1 || pipeline.publications != 1 || pipeline.notifications != 1 || pipeline.observations != 2 ||
        pipeline.changes != int(bool(pipeline.result.sample))) return invalid();
    if (pipeline.result.sample) {
        const int frames = elastik_original_file_frame_count(pipeline.result.sample->file);
        if (pipeline.mapping.loop_start() != 0 || pipeline.mapping.loop_stop() != frames - 1) return invalid();
        if (!pipeline.mapping.update(input) || !selected() ||
            pipeline.executions != 1 || !pipeline.queued.jobs.empty() || !pipeline.active.jobs.empty() || pipeline.changes != 2) return invalid();
    }
#ifdef ELASTIK_RENDER_CACHE_INTEGRATION
    if (pipeline.result.sample && !pipeline.cache.selected(pipeline.mapping.active_sample())) return invalid();
#endif
#ifdef ELASTIK_DISK_CACHE_INTEGRATION
    pipeline.result.sample = pipeline.mapping.active_sample();
#endif
#ifdef ELASTIK_RESTART_CACHE_INTEGRATION
    if (pipeline.result.sample) {
        // A fresh cache, tables, job controller and mapping share only the
        // directory already written. No metadata or sample handle is copied.
        ClassicQueueIntegration restarted(pipeline.cache.directory);
        RenderCacheDirectory index(restarted.cache.disk, restarted.cache.files.directory_platform());
        if (!index.rebuild() || restarted.cache.entries.size() != 1 || !restarted.mapping.update(input) ||
            restarted.mapping.rendering() || !restarted.mapping.active_sample() || restarted.executions != 0 ||
            restarted.publications != 0 || restarted.notifications != 0 || !restarted.queued.jobs.empty() ||
            !restarted.active.jobs.empty() || restarted.changes != 1 ||
            restarted.mapping.loop_start() != pipeline.mapping.loop_start() ||
            restarted.mapping.loop_stop() != pipeline.mapping.loop_stop() ||
            restarted.cache.usage(pipeline.cache.path) != std::optional<int32_t>(1)) return invalid();
        pipeline.result.sample = restarted.mapping.active_sample();
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
        if(restarted.file_error||restarted.file_registry.client_count()!=2||!restarted.file_runtime.primary()||!restarted.file_runtime.secondary())return invalid();
        const auto cache=restarted.file_registry.resolve(restarted.mapping.active_sample());
        if(!cache||cache->statistics().clients!=2||cache->statistics().active_records!=4)return invalid();
        if(playback&&elastik_original_file_frame_count(pipeline.result.sample->file)>1&&file.channel_format==2&&!playback(playback_context,restarted.file_runtime,restarted.mapping))return invalid();
#endif
    }
#endif
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
    if(pipeline.file_error)return invalid();
#endif
    return pipeline.result;
}
} // namespace elastik_test
