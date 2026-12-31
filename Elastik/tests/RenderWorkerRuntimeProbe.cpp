#include "../src/RenderWorkers.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <map>
#include <set>

using namespace elastik_state;
static thread_local int pending_local=0;
struct Table : RenderJobTable {
    std::map<std::u16string,RenderJobPtr,std::less<>> data;
    RenderJobPtr get(std::u16string_view k)const override{auto i=data.find(k);return i==data.end()?RenderJobPtr{}:i->second;}
    void set(std::u16string_view k,RenderJobPtr v)override{data[std::u16string(k)]=std::move(v);}
    void erase(std::u16string_view k)override{auto i=data.find(k);if(i!=data.end())data.erase(i);}
    std::vector<RenderJobPtr> values()const override{std::vector<RenderJobPtr> r;for(auto& x:data)r.push_back(x.second);return r;}
    std::optional<std::u16string> first_key()const override{return data.empty()?std::nullopt:std::optional<std::u16string>(data.begin()->first);}
};
struct Sample {
    ElastikOriginalSampleFile file{};ElastikOriginalFileOpenState opened{};
    explicit Sample(int frames){file.known_frames=frames;file.channel_format=2;file.sample_rate=44100;opened.file=&file;}
    static OpenedSample make(int n){auto s=std::make_shared<Sample>(n);return OpenedSample(s,&s->opened);}
};
struct Host {
    std::thread::id owner=std::this_thread::get_id();
    std::recursive_mutex cache_mutex;
    std::map<std::u16string,OpenedSample,std::less<>> ready;
    Table queued,active;
    RenderJobController jobs{job_services(),queued,active};
    NotificationThreads registry{notification_services(),this,wake};
    NotificationThreadAttachment main=registry.attach_current(true);
    std::shared_ptr<NotificationCenter> center=registry.current_center();
    DistributedNotifications hub{registry.distributed_services()};
    std::array<std::unique_ptr<MappingSampleBinding>,4> mappings;
    OpenedSample source=Sample::make(128);
    std::mutex gate;
    std::condition_variable cv;
    bool allow=false,allow_transport=false;
    int started=0,completed=0,executing=0,max_executing=0,transport_started=0;
    std::atomic<int> transport_done{0};
    std::atomic<int> wakes{0},warnings{0};
    std::atomic<int> local_deliveries{0};
    std::atomic<bool> failed{false};
    int deliveries=0,probe_deliveries=0;
    std::array<int,2> next_probe{};
    Host(){for(auto& m:mappings)m=std::make_unique<MappingSampleBinding>(mapping_services());}
    static Host& self(void* p){return *static_cast<Host*>(p);}
    static bool valid(void*,NotificationIdentity id){return id!=0;}
    static void warning(void* p,NotificationDiagnostic){++self(p).warnings;}
    static void deliver(void* p,NotificationIdentity id,const Notification& n){auto& h=self(p);
        if(n.name==u"after_job"){
            if(id!=88||pending_local!=1||h.registry.current_is_main())h.failed=true;
            pending_local=0;++h.local_deliveries;h.registry.current_center()->remove(88,u"after_job");return;
        }
        if(std::this_thread::get_id()!=h.owner||!h.registry.current_is_main()){h.failed=true;return;}
        if(n.name==u"probe"){
            const int producer=int(n.sender.identity-0x100000010ull),sequence=int(n.user_info.identity)-producer*1000;
            if(id!=77||producer<0||producer>1||sequence!=h.next_probe[size_t(producer)]++)h.failed=true;
            ++h.probe_deliveries;return;
        }
        bool found=false;for(auto& mapping:h.mappings)if(reinterpret_cast<NotificationIdentity>(mapping.get())==id){++h.deliveries;mapping->notification(n.name);found=true;break;}
        if(!found)h.failed=true;
    }
    static void wake(void* p){auto& h=self(p);++h.wakes;std::lock_guard<std::mutex> g(h.gate);h.cv.notify_all();}
    NotificationServices notification_services(){return {this,valid,deliver,warning};}
    static OpenedSample lookup(void* p,std::u16string_view key){auto& h=self(p);std::lock_guard<std::recursive_mutex> g(h.cache_mutex);auto i=h.ready.find(key);return i==h.ready.end()?OpenedSample{}:i->second;}
    static std::u16string canonical(void*,std::u16string_view k){return std::u16string(k);}
    static std::u16string path(void*,std::u16string_view k){return u"/cache"+std::u16string(k);}
    static void execute(void* p,const RenderJobPtr& job){auto& h=self(p);
        if(!h.registry.current_token()||h.registry.current_is_main()||pending_local)h.failed=true;
        {
            std::unique_lock<std::mutex> g(h.gate);++h.started;++h.executing;h.max_executing=std::max(h.max_executing,h.executing);h.cv.notify_all();
            if(!h.cv.wait_for(g,std::chrono::seconds(5),[&h]{return h.allow;}))h.failed=true;
        }
        if(!h.jobs.complete(job,Sample::make(256+int(job->key().back()))))h.failed=true;
        auto local=h.registry.current_center();pending_local=1;
        if(!local||!local->observe(88,u"after_job")||!local->post(u"after_job",{h.registry.current_token(),{}}))h.failed=true;
        {std::lock_guard<std::mutex> g(h.gate);--h.executing;++h.completed;h.cv.notify_all();}
    }
    static void publish(void* p,const RenderJob& job,const OpenedSample& sample){auto& h=self(p);std::lock_guard<std::recursive_mutex> g(h.cache_mutex);h.ready[job.key()]=sample;}
    static void post_ready(void* p,MappingSampleBinding& mapping){auto& h=self(p);if(!h.hub.post(u"renderingReady",{reinterpret_cast<NotificationIdentity>(&mapping),{}}))h.failed=true;}
    RenderJobServices job_services(){return {this,lookup,canonical,path,execute,publish,post_ready};}
    static OpenedSample request(void* p,MappingSampleBinding& m,std::u16string_view k){return self(p).jobs.request(m,k);}
    static void detach(void* p,MappingSampleBinding& m){if(!self(p).jobs.detach(m))self(p).failed=true;}
    static void observe(void* p,MappingSampleBinding& m,bool enabled){auto& h=self(p);if(std::this_thread::get_id()!=h.owner){h.failed=true;return;}
        auto center=h.registry.current_center();const auto id=reinterpret_cast<NotificationIdentity>(&m);
        if(!center||(enabled?!center->observe(id,u"renderingReady",id):!center->remove(id,u"renderingReady",id)))h.failed=true;
    }
    static void replace(void*,MappingSampleBinding&,const OpenedSample&,const OpenedSample&){}
    static void changed(void*,MappingSampleBinding&){}
    MappingSampleServices mapping_services(){return {this,request,detach,lookup,observe,replace,changed};}
    bool update(int i,std::optional<std::u16string> key){MappingSampleInput input{};input.stop_degree=360;
        input.prepared.plan.kind=key?SampleTransformKind::Render:SampleTransformKind::Direct;input.prepared.source.sample=key?source:OpenedSample{};
        input.prepared.render_cache_key=std::move(key);return mappings[size_t(i)]->update(std::move(input));}
    template<class P>bool wait(P predicate){std::unique_lock<std::mutex> g(gate);return cv.wait_for(g,std::chrono::seconds(5),predicate);}
};
int main(){
    std::vector<std::pair<const char*,bool>> checks;const auto check=[&](const char* n,bool ok){checks.emplace_back(n,ok);};
    Host h;check("main-context-attached-with-64-bit-token",h.main&&h.registry.current_is_main()&&h.main.token()>0xffffffffull&&h.registry.attached_count()==1);
    check("current-center-lazy-singleton",h.center&&h.registry.current_center()==h.center);
    {auto nested=h.registry.attach_current();check("nested-attachment-reuses-main-context",nested&&nested.token()==h.main.token()&&h.registry.attached_count()==1&&h.registry.current_is_main());}
    check("nested-detach-keeps-outer-context",h.registry.attached_count()==1&&h.registry.current_center()==h.center);
    bool wrong_reset=true;std::thread wrong([&]{wrong_reset=h.main.reset();});wrong.join();
    check("wrong-thread-detach-refused",!wrong_reset&&h.main&&h.registry.attached_count()==1);
    auto bad_services=h.registry.distributed_services();bad_services.unlock_registry=nullptr;DistributedNotifications bad(bad_services);
    check("incomplete-registry-lock-pair-refused",!bad.post(u"probe",{1,{}}));
    check("two-render-requests-queued",h.update(0,u"/A")&&h.update(1,u"/B"));
    RenderWorkers workers(h.registry,h.jobs);check("two-workers-start-with-registration-handshake",workers.start(2));
    const bool both=h.wait([&]{return h.started>=2;});check("two-jobs-execute-concurrently",both&&h.max_executing==2&&workers.running()==2);
    const auto centers=h.registry.centers();int nulls=0;for(auto& c:centers)nulls+=!c;
    check("worker-centers-lazy-before-first-drain",h.registry.attached_count()==3&&centers.size()==3&&nulls==2);
    check("owner-detaches-active-and-queues-replacement-during-render",h.update(0,u"/C")&&h.update(2,u"/B")&&h.update(3,u"/D")&&h.update(3,{}));
    {auto g=h.jobs.lock();check("active-job-retained-and-last-queued-observer-removed",h.active.data.size()==2&&h.queued.data.size()==1&&h.queued.data.count(u"/C"));}
    {std::lock_guard<std::mutex> g(h.gate);check("controller-lock-released-during-render",h.completed==0&&!h.failed);}
    workers.request_stop();{std::lock_guard<std::mutex> g(h.gate);h.allow=true;h.cv.notify_all();}
    check("stop-still-processes-already-pending-job",h.wait([&]{return h.completed==3;}));
    check("workers-join-only-at-shutdown",workers.join()&&workers.running()==0&&!workers.failed()&&workers.cycles()==2);
    check("worker-local-notifications-drained-after-each-job",h.local_deliveries==3&&!h.failed);
    check("worker-exit-removes-registry-contexts",h.registry.attached_count()==1);
    check("worker-completion-stays-queued-before-owner-drain",h.deliveries==0&&h.center->queued_notifications().size()==3&&h.wakes==3);
    check("ready-delivered-on-owner-thread",h.registry.drain_current()&&h.deliveries==3&&!h.failed&&h.warnings==0);
    check("replacement-and-shared-job-observers-resolve-results",!h.mappings[0]->rendering()&&!h.mappings[1]->rendering()&&!h.mappings[2]->rendering()&&
        h.mappings[0]->active_sample()&&h.mappings[1]->active_sample()==h.mappings[2]->active_sample()&&!h.mappings[3]->active_sample());
    {auto g=h.jobs.lock();check("all-queues-and-observers-clean-after-completion",h.queued.data.empty()&&h.active.data.empty()&&h.center->observer_records().empty());}
    check("worker-runtime-cannot-restart",!workers.start(1));
    RenderWorkers zero(h.registry,h.jobs);check("zero-worker-count-is-supported",zero.start(0)&&zero.join()&&zero.running()==0&&zero.cycles()==0);
    RenderWorkers over(h.registry,h.jobs);check("thread-map-capacity-checked-before-spawn",!over.start(1024)&&h.registry.attached_count()==1);
    RenderWorkers stopped(h.registry,h.jobs);stopped.request_stop();check("initial-stop-skips-processing",stopped.start(1)&&stopped.join()&&stopped.cycles()==0&&h.registry.attached_count()==1);
    RenderWorkerPools incomplete{};incomplete.create=[](void*){return std::uintptr_t(1);};RenderWorkers pool_bad(h.registry,h.jobs,incomplete);
    check("incomplete-pool-services-refused",!pool_bad.start(1));
    check("hardware-worker-count-has-failure-fallback",RenderWorkers::default_worker_count()>0&&original_render_worker_count(false,99)==1&&original_render_worker_count(true,0)==0);
    check("probe-observer-registered",h.center->observe(77,u"probe"));
    std::array<std::thread,2> producers;
    for(int id=0;id<2;++id)producers[size_t(id)]=std::thread([&,id]{
        auto attached=h.registry.attach_current(false,true);if(!attached){h.failed=true;return;}
        {std::unique_lock<std::mutex> g(h.gate);++h.transport_started;h.cv.notify_all();if(!h.cv.wait_for(g,std::chrono::seconds(5),[&]{return h.allow_transport;}))h.failed=true;}
        auto own=h.registry.current_center();if(!own||h.registry.current_center()!=own)h.failed=true;
        for(int i=0;i<64;++i)if(!h.hub.post(u"probe",{NotificationIdentity(0x100000010ull+id),{}},{NotificationIdentity(id*1000+i),{}},NotificationMode::WhenIdle,0))h.failed=true;
        {std::lock_guard<std::mutex> g(h.gate);++h.transport_done;h.cv.notify_all();}
    });
    check("foreign-threads-attach-before-center-allocation",h.wait([&]{return h.transport_started==2;})&&h.registry.attached_count()==3);
    {std::lock_guard<std::mutex> g(h.gate);h.allow_transport=true;h.cv.notify_all();}
    bool drained=true;
    while(h.probe_deliveries<128){
        if(!h.wait([&]{return h.center->has_queued()||h.transport_done==2;})){drained=false;break;}
        if(!h.registry.drain_current()){drained=false;break;}
        if(h.transport_done==2&&!h.center->has_queued()&&h.probe_deliveries<128){drained=false;break;}
    }
    for(auto& thread:producers)thread.join();
    check("concurrent-broadcasts-preserve-per-sender-FIFO",drained&&!h.failed&&h.probe_deliveries==128&&h.next_probe[0]==64&&h.next_probe[1]==64);
    check("broadcast-registry-scopes-released-after-thread-exit",h.registry.attached_count()==1&&h.wakes==131&&h.warnings==0);
    check("probe-observer-removed",h.center->remove(77,u"probe"));
    check("main-detach-clears-native-TLS",h.main.reset()&&h.registry.attached_count()==0&&h.registry.current_token()==0&&!h.registry.current_center()&&!h.registry.drain_current());
    {auto again=h.registry.attach_current(true);check("reattach-creates-fresh-thread-and-center",again&&h.registry.current_center()!=h.center&&h.registry.current_is_main());}
    check("all-contexts-released",h.registry.attached_count()==0&&!h.failed);
    int passed=0;for(auto& c:checks)passed+=c.second;
    std::printf("{\"passed\":%d,\"total\":%zu,\"workers\":2,\"concurrent_jobs\":2,\"completed_jobs\":3,\"ready_deliveries\":%d,\"transport_deliveries\":%d,\"worker_wakes\":%d,\"local_job_deliveries\":%d,\"checks\":[",passed,checks.size(),h.deliveries,h.probe_deliveries,h.wakes.load(),h.local_deliveries.load());
    for(size_t i=0;i<checks.size();++i)std::printf("%s{\"name\":\"%s\",\"passed\":%s}",i?",":"",checks[i].first,checks[i].second?"true":"false");
    std::puts("]}");return passed==int(checks.size())?0:1;
}
