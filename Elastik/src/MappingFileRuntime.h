#pragma once
#include "CachedSampleFile.h"
#include "OriginalMappingFileClients.h"
#include "OriginalMappingSampleBinding.h"
#include "OriginalProgramVoice.h"
#include <map>

namespace elastik_state {
struct MappingFileHooks {
    void* context=nullptr;
    bool (*is_cached)(void*,const OpenedSample&)=nullptr;
    void (*usage)(void*,int operation,const OpenedSample&)=nullptr;
    void (*close)(void*,const OpenedSample&)=nullptr;
    void (*diagnostic)(void*,int first,int last)=nullptr;
};

// Owner/control-thread registry. It shares a single cache container by the
// opened SampleFile's native identity, without merging separate file opens by
// path. Records own their sources/container until client reference release.
// Metadata/reader contents stay stable while attached; replace using another
// opened sample when the source changes.
// Pump/reads use CachedSampleFile's lock; registry mutation is serialized by
// the caller with mapping updates and voice rendering.
class SampleClientRegistry {
public:
    std::shared_ptr<CachedSampleFile> resolve(const OpenedSample&);
    std::size_t client_count()const noexcept{return clients_.size();}
private:
    friend class MappingFileRuntime;
    struct Record {OpenedSample source;std::shared_ptr<CachedSampleFile> cache;std::unique_ptr<CachedFileClient> client;};
    OpenedSample source(FileIdentity)const;
    ClientIdentity acquire(FileIdentity);
    CachedFileClient* client(ClientIdentity)const;
    FileIdentity client_file(ClientIdentity)const;
    void detach(ClientIdentity);
    void unreference(ClientIdentity);
    std::map<FileIdentity,std::weak_ptr<ElastikOriginalFileOpenState>> sources_;
    std::map<FileIdentity,std::weak_ptr<CachedSampleFile>> caches_;
    std::map<ClientIdentity,std::unique_ptr<Record>> clients_;
};

// Two clients of one mapping, plus its cache-usage/close callbacks. The host
// invokes replace from MappingSampleServices::replace_file and adjust from
// prepare_clients. Clear while the cache hooks/registry are still alive.
// Hooks are serialized/nonthrowing. GN reader close remains a host service;
// this runtime does not mutate an owned WAVE snapshot into a closed GN reader.
class MappingFileRuntime {
public:
    explicit MappingFileRuntime(SampleClientRegistry&,MappingFileHooks={});
    ~MappingFileRuntime();
    MappingFileRuntime(const MappingFileRuntime&)=delete;
    MappingFileRuntime& operator=(const MappingFileRuntime&)=delete;
    bool replace(OpenedSample);
    bool adjust(int first,int last);
    // Borrowed clients: the runtime alone releases/destroys them.
    CachedFileClient* primary()const;
    CachedFileClient* secondary()const;
    const OpenedSample& current()const noexcept{return current_;}
    bool trigger(ProgramVoicePlayback&,const MappingSampleBinding&,const ProgramMapping&,int channels,uint8_t note,uint8_t velocity,int offset);
    bool release(ProgramVoicePlayback&,const MappingSampleBinding&,const ProgramMapping&,int channels,uint8_t velocity,int offset);
    VoiceRenderResult render(ProgramVoicePlayback&,const MappingSampleBinding&,const ProgramMapping&,
        float* const* outputs,int channels,int frames,ProgramVoiceFilterContext* filter=nullptr);
private:
    bool ready(const MappingSampleBinding&)const;
    MappingFileClientServices services();
    SampleClientRegistry& registry_;
    MappingFileHooks hooks_;
    MappingFileClients policy_;
    OpenedSample current_;
    bool failed_=false;
};
} // namespace elastik_state
