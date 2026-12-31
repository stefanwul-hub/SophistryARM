#include "CachedSampleFile.h"
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace elastik_state {
struct CachedFileState {
    struct Storage {
        ElastikOriginalSampleCache cache{};
        ElastikOriginalCacheRefill refill{};
        ElastikOriginalCacheLifecycle life{};
    };
    OpenedSample source;
    ElastikOriginalSampleFile file;
    mutable std::recursive_mutex mutex;
    std::unique_ptr<Storage> storage;
    ElastikOriginalCacheLifecycle* cache_owner=nullptr;
    ElastikOriginalCacheScratch scratch{};
    ElastikOriginalCachePlatform platform;
    FileClients clients;
    int creations=0,releases=0,starts=0,stops=0,refills=0,warnings=0;
    bool timer_active=false;
    int timer_token=0;
    explicit CachedFileState(OpenedSample s):source(std::move(s)),file(*source->file),
        platform{this,allocate,deallocate,reference,warning,create_timer,cancel_timer},
        clients(file,cache_owner,{this,ensure,drop,process,file_reference}) { file.cache=nullptr; }
    ~CachedFileState(){if(cache_owner)drop(this);std::free(scratch.data);}
    static CachedFileState& self(void* p){return *static_cast<CachedFileState*>(p);}
    static void* allocate(void*,int kind,int count){
        std::size_t width=1;
        if(kind==ElastikCacheSlots)width=sizeof(ElastikOriginalCacheBlock);
        else if(kind==ElastikCacheMap)width=sizeof(int);
        else if(kind==ElastikCacheClients)width=sizeof(ElastikOriginalCacheClient);
        void* p=std::calloc(std::size_t(count),width);
        if(!p)std::terminate(); // Successful allocation is the translated API contract.
        return p;
    }
    static void deallocate(void*,int,void* p){std::free(p);}
    static void reference(void*,int,void*){}
    static void file_reference(void*,int,ElastikOriginalSampleFile*){}
    static void warning(void* p,int){++self(p).warnings;}
    static void* create_timer(void* p,void(*)(void*),void*,double seconds,bool repeat){
        auto& s=self(p);if(seconds!=0.2||!repeat)std::terminate();s.timer_active=true;++s.starts;return &s.timer_token;
    }
    static void cancel_timer(void* p,void*){auto& s=self(p);s.timer_active=false;++s.stops;}
    static float* block(void* p,int bytes){return static_cast<float*>(allocate(p,ElastikCacheSamples,bytes));}
    static void capacity(void* p){++self(p).warnings;}
    static double clock(void*){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
    static void ensure(void* p){
        auto& s=self(p);s.storage=std::make_unique<Storage>();auto& a=*s.storage;
        a.refill.cache=&a.cache;a.refill.platform_context=p;a.refill.allocate_block=block;a.refill.capacity_warning=capacity;a.refill.clock_seconds=clock;
        a.life.cache=&a.cache;a.life.refill=&a.refill;a.life.platform=&s.platform;a.life.process=process;a.life.process_context=p;
        elastik_original_cache_initialize(&a.life);s.cache_owner=&a.life;s.file.cache=&a.cache;
        elastik_original_sound_cache_configure(&a.life,&s.file,&s.scratch);
        elastik_original_cache_start(&a.life);++s.creations;
    }
    static void drop(void* p){
        auto& s=self(p);if(!s.cache_owner)return;
        elastik_original_cache_stop(s.cache_owner);elastik_original_cache_dispose(s.cache_owner);
        s.file.cache=nullptr;s.cache_owner=nullptr;s.storage.reset();++s.releases;
    }
    static void process(void* p){auto& s=self(p);if(s.storage){++s.refills;elastik_original_cache_refill(&s.storage->refill);}}
};
CachedFileClient::CachedFileClient(std::shared_ptr<CachedFileState> state):owner_(std::move(state)){}
CachedFileClient::~CachedFileClient(){release();}
bool CachedFileClient::release(){
    auto owner=owner_;if(!owner||!attached_)return false;
    std::lock_guard<std::recursive_mutex> guard(owner->mutex);
    const bool ok=owner->clients.release(client_);if(ok){attached_=false;owner_.reset();}return ok;
}
bool CachedFileClient::set_range(int first,int count,double before,double after){
    auto s=owner_;if(!s||!attached_)return false;std::lock_guard<std::recursive_mutex> guard(s->mutex);
    return s->clients.set_range(client_,first,count,before,after);
}
bool CachedFileClient::prepare(int first,int count,double before,double after){
    auto s=owner_;if(!s||!attached_)return false;std::lock_guard<std::recursive_mutex> guard(s->mutex);
    return s->clients.prepare(client_,first,count,before,after);
}
bool CachedFileClient::invalidate(){
    auto s=owner_;if(!s||!attached_)return false;std::lock_guard<std::recursive_mutex> guard(s->mutex);
    return s->clients.invalidate(client_);
}
bool CachedFileClient::read(float* out,int channel,int first,int count,double before,double after,bool direct){
    auto s=owner_;if(!s||!attached_||!out||channel<0||count<0||count>std::numeric_limits<int>::max()/4)return false;
    std::lock_guard<std::recursive_mutex> guard(s->mutex);
    return elastik_original_read_file_and_prepare(&s->file,client_.read_window,out,channel,first,count,before,after,direct);
}
std::unique_lock<std::recursive_mutex> CachedFileClient::lock(){return owner_?std::unique_lock<std::recursive_mutex>(owner_->mutex):std::unique_lock<std::recursive_mutex>();}
ElastikOriginalSampleHandle CachedFileClient::handle(bool direct)const noexcept{return {client_.file,client_.read_window,direct};}
std::shared_ptr<CachedSampleFile> CachedSampleFile::create(OpenedSample source){
    if(!source||!source->file)return {};
    const auto& file=*source->file;
    if(!file.reader||!file.reader->read||(!file.known_frames&&!file.reader->frame_count)||!file.lock||!file.unlock)return {};
    const int frames=elastik_original_file_frame_count(&file);
    const unsigned channels=file.channel_format&0x100u?file.channel_format&255u:file.channel_format;
    const int width=elastik_original_sample_bytes(file.sample_format);
    if(frames<0||channels<1||channels>8||width<1||width>8||!std::isfinite(file.sample_rate)||file.sample_rate<=0||
       int64_t(frames)*channels*4>std::numeric_limits<int>::max())return {};
    if(file.separate_channel_readers==1&&(channels!=2||!file.channel_readers||!file.channel_readers[0]||!file.channel_readers[1]||
       !file.channel_readers[0]->read||!file.channel_readers[1]->read))return {};
    auto state=std::make_shared<CachedFileState>(std::move(source));
    return std::shared_ptr<CachedSampleFile>(new CachedSampleFile(std::move(state)));
}
std::unique_ptr<CachedFileClient> CachedSampleFile::acquire(){
    std::lock_guard<std::recursive_mutex> guard(state_->mutex);
    auto client=std::unique_ptr<CachedFileClient>(new CachedFileClient(state_));
    if(!state_->clients.acquire(client->client_))return {};
    client->attached_=true;return client;
}
bool CachedSampleFile::pump(){
    std::lock_guard<std::recursive_mutex> guard(state_->mutex);
    if(!state_->timer_active||!state_->cache_owner)return false;
    CachedFileState::process(state_.get());return true;
}
CachedFileStatistics CachedSampleFile::statistics()const{
    std::lock_guard<std::recursive_mutex> guard(state_->mutex);auto& s=*state_;int high=0,active=0;
    if(s.file.cache){high=s.file.cache->client_count;for(int i=0;i<high;++i)active+=bool(s.file.cache->clients[i].active);}
    return {s.creations,s.releases,s.starts,s.stops,s.refills,s.warnings,int(s.clients.clients().size()),high,active};
}
const ElastikOriginalSampleFile& CachedSampleFile::file()const noexcept{return state_->file;}
} // namespace elastik_state
