#include "MappingFileRuntime.h"

namespace elastik_state {
namespace {
FileIdentity identity(const OpenedSample& sample){return sample?reinterpret_cast<FileIdentity>(sample->file):0;}
MappingFileRuntime& runtime(void* p){return *static_cast<MappingFileRuntime*>(p);}
}
std::shared_ptr<CachedSampleFile> SampleClientRegistry::resolve(const OpenedSample& source){
    if(!source||!source->file)return {};
    for(auto it=caches_.begin();it!=caches_.end();)if(it->second.expired())it=caches_.erase(it);else ++it;
    for(auto it=sources_.begin();it!=sources_.end();)if(it->second.expired())it=sources_.erase(it);else ++it;
    const auto id=identity(source);auto cache=caches_[id].lock();
    if(!cache){cache=CachedSampleFile::create(source);if(!cache)return {};caches_[id]=cache;}
    sources_[id]=source;return cache;
}
OpenedSample SampleClientRegistry::source(FileIdentity file)const{
    const auto it=sources_.find(file);return it==sources_.end()?OpenedSample{}:it->second.lock();
}
ClientIdentity SampleClientRegistry::acquire(FileIdentity file){
    auto opened=source(file);auto cache=resolve(opened);if(!cache)return 0;
    auto client=cache->acquire();if(!client)return 0;
    auto record=std::make_unique<Record>(Record{std::move(opened),std::move(cache),std::move(client)});
    const auto id=reinterpret_cast<ClientIdentity>(record.get());clients_.emplace(id,std::move(record));return id;
}
CachedFileClient* SampleClientRegistry::client(ClientIdentity id)const{
    const auto it=clients_.find(id);return it==clients_.end()?nullptr:it->second->client.get();
}
FileIdentity SampleClientRegistry::client_file(ClientIdentity id)const{
    const auto it=clients_.find(id);return it==clients_.end()?0:identity(it->second->source);
}
void SampleClientRegistry::detach(ClientIdentity id){if(auto* p=client(id))p->release();}
void SampleClientRegistry::unreference(ClientIdentity id){clients_.erase(id);}
MappingFileRuntime::MappingFileRuntime(SampleClientRegistry& registry,MappingFileHooks hooks)
    :registry_(registry),hooks_(hooks),policy_(services()){}
MappingFileRuntime::~MappingFileRuntime(){replace({});}
MappingFileClientServices MappingFileRuntime::services(){
    return {this,
        [](void*){return true;}, // This native host always owns its cache service context.
        [](void* p,ClientIdentity c){return runtime(p).registry_.client_file(c);},
        [](void* p,FileIdentity f){auto& s=runtime(p);return s.hooks_.is_cached&&s.hooks_.is_cached(s.hooks_.context,s.registry_.source(f));},
        [](void* p,int op,FileIdentity f){auto& s=runtime(p);if(s.hooks_.usage)s.hooks_.usage(s.hooks_.context,op,s.registry_.source(f));},
        [](void* p,FileIdentity f){auto& s=runtime(p);if(s.hooks_.close)s.hooks_.close(s.hooks_.context,s.registry_.source(f));},
        [](void* p,FileIdentity f){auto& s=runtime(p);auto c=s.registry_.acquire(f);s.failed_|=!c;return c;},
        [](void* p,FileIdentity,ClientIdentity c){runtime(p).registry_.detach(c);},
        [](void* p,int op,int kind,std::uintptr_t id){
            // current_ and the call's next parameter pin the old/new sources.
            // The mapping owns each client exactly once after acquisition.
            if(kind==2&&op==2)runtime(p).registry_.unreference(id);
        },
        [](void* p,FileIdentity f){return elastik_original_file_frame_count(runtime(p).registry_.source(f)->file);},
        [](void* p,FileIdentity f){return runtime(p).registry_.source(f)->file->sample_rate;},
        [](void* p,ClientIdentity c,int first,int count,double before,double after){auto& s=runtime(p);auto* client=s.registry_.client(c);
            s.failed_|=!client||!client->prepare(first,count,before,after);},
        [](void* p,ClientIdentity c,int first,int count,double before,double after){auto& s=runtime(p);auto* client=s.registry_.client(c);
            s.failed_|=!client||!client->set_range(first,count,before,after);},
        [](void* p,int first,int last){auto& s=runtime(p);if(s.hooks_.diagnostic)s.hooks_.diagnostic(s.hooks_.context,first,last);}
    };
}
bool MappingFileRuntime::replace(OpenedSample next){
    if(hooks_.is_cached&&(!hooks_.usage||!hooks_.close))return false;
    // Validate before releasing an existing pair. The strong temporary keeps
    // this container discoverable throughout both acquisitions.
    auto cache=next?registry_.resolve(next):std::shared_ptr<CachedSampleFile>{};
    if(next&&!cache)return false;
    failed_=false;const bool ok=policy_.replace(identity(next));current_=std::move(next);return ok&&!failed_;
}
bool MappingFileRuntime::adjust(int first,int last){failed_=false;return policy_.adjust(first,last)&&!failed_;}
CachedFileClient* MappingFileRuntime::primary()const{return registry_.client(policy_.primary());}
CachedFileClient* MappingFileRuntime::secondary()const{return registry_.client(policy_.secondary());}
bool MappingFileRuntime::ready(const MappingSampleBinding& mapping)const{
    return !mapping.rendering()&&current_&&mapping.active_sample()&&identity(mapping.active_sample())==identity(current_)&&primary();
}
bool MappingFileRuntime::trigger(ProgramVoicePlayback& voice,const MappingSampleBinding& binding,const ProgramMapping& mapping,
    int channels,uint8_t note,uint8_t velocity,int offset){
    if(!ready(binding))return false;
    auto* client=primary();auto guard=client->lock();const auto handle=client->handle();
    return trigger_program_voice(voice,mapping,*handle.file,channels,note,velocity,offset);
}
bool MappingFileRuntime::release(ProgramVoicePlayback& voice,const MappingSampleBinding& binding,const ProgramMapping& mapping,
    int channels,uint8_t velocity,int offset){
    if(!ready(binding))return false;
    auto* client=primary();auto guard=client->lock();const auto handle=client->handle();
    return release_program_voice(voice,mapping,*handle.file,channels,velocity,offset);
}
VoiceRenderResult MappingFileRuntime::render(ProgramVoicePlayback& voice,const MappingSampleBinding& binding,const ProgramMapping& mapping,
    float* const* outputs,int channels,int frames,ProgramVoiceFilterContext* filter){
    if(!voice.active)return {VoiceRenderStatus::Inactive,0};
    // Original 0x14a466 hides the client while waiting; 0x1532f8 then returns
    // without advancing the voice or touching the output buffers.
    if(!ready(binding))return {VoiceRenderStatus::Rendered,0};
    auto* client=primary();auto guard=client->lock();auto handle=client->handle();
    voice.loop.chunk.sample_frames=elastik_original_file_frame_count(handle.file);
    return render_program_voice(voice,mapping,handle,outputs,channels,frames,filter);
}
} // namespace elastik_state
