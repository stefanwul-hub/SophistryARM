#include "MappingFileTestHost.h"
#include "../src/OriginalWaveFile.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <set>
#include <thread>
#include <limits>

using namespace elastik_state;
using namespace elastik_test;
struct Directory {
    std::filesystem::path path=std::filesystem::temp_directory_path()/std::filesystem::path("elastik-mapping-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Directory(){if(!std::filesystem::create_directory(path))std::terminate();}
    ~Directory(){std::error_code e;std::filesystem::remove_all(path,e);}
};
struct Hooks {
    std::set<const ElastikOriginalSampleFile*> cached;
    int usages=0,closes=0;bool valid=true;
    static bool is_cached(void* p,const OpenedSample& s){return s&&static_cast<Hooks*>(p)->cached.count(s->file);}
    static void usage(void* p,int op,const OpenedSample& s){auto& h=*static_cast<Hooks*>(p);h.valid&=bool(s);h.usages+=op==1?1:-1;}
    static void close(void* p,const OpenedSample& s){auto& h=*static_cast<Hooks*>(p);h.valid&=bool(s);++h.closes;}
    MappingFileHooks services(){return {this,is_cached,usage,close,nullptr};}
};
int main(){
    std::vector<std::pair<const char*,bool>> checks;
    const auto check=[&](const char* name,bool result){checks.emplace_back(name,result);};
    Directory dir;auto inputA=MappingTestSample::make(65003,0),inputB=MappingTestSample::make(65003,1);
    const auto pathA=dir.path/"a.wav",pathB=dir.path/"b.wav";
    check("two-real-WAVE-files-written",write_rendered_wave_file(pathA,*inputA->file)==WaveWriteStatus::Complete&&write_rendered_wave_file(pathB,*inputB->file)==WaveWriteStatus::Complete);
    auto a=open_rendered_wave_file(pathA).sample,b=open_rendered_wave_file(pathB).sample,same_path=open_rendered_wave_file(pathA).sample;
    check("owned-WAVE-snapshots-opened",a&&b&&same_path);if(!a||!b||!same_path)return 2;
    std::weak_ptr<ElastikOriginalFileOpenState> weakA=a,weakB=b;
    SampleClientRegistry registry;Hooks hooks;hooks.cached.insert(b->file);
    MappingFileTestHost one(registry,hooks.services()),two(registry),three(registry);
    ProgramMapping mapping{};mapping.mix.volume=1;mapping.mix.panorama=0.5f;mapping.loop.stop_degree=360;
    auto cacheA=registry.resolve(a);check("registry-reuses-opened-file-container",cacheA&&registry.resolve(a)==cacheA);
    check("two-mappings-attached-to-same-opened-file",one.update(a,mapping)&&two.update(a,mapping));
    auto stats=cacheA->statistics();check("shared-cache-four-clients-eight-records",registry.client_count()==4&&stats.clients==4&&stats.active_records==8&&stats.cache_creations==1);
    check("same-file-replacement-reacquires-pair",one.update(a,mapping));stats=cacheA->statistics();
    check("shared-cache-keeps-original-ahead-records",stats.clients==4&&stats.active_records==10&&stats.record_high_water==10&&stats.cache_creations==1);
    check("new-file-replaces-only-one-mapping",one.update(b,mapping)&&two.files.current()==a&&registry.client_count()==4);
    auto cacheB=registry.resolve(b);stats=cacheA->statistics();
    check("old-cache-remains-for-other-mapping",stats.clients==2&&stats.active_records==8&&stats.cache_releases==0&&cacheB!=cacheA);
    check("cached-path-usage-retained-on-selection",hooks.usages==1&&hooks.closes==0&&hooks.valid);
    check("same-path-distinct-open-remains-distinct",three.update(same_path,mapping)&&registry.resolve(same_path)!=cacheA&&registry.client_count()==6);
    const auto prior_clients=registry.client_count();check("wrapped-loop-adjusts-both-clients-without-replacement",two.binding.set_loop_degrees(300,60)&&registry.client_count()==prior_clients&&two.files.primary()&&two.files.secondary());
    const int old_first=one.binding.loop_start(),old_last=one.binding.loop_stop();const auto prep_count=one.preparations;
    check("invalid-degrees-rejected-without-preparation",!one.binding.set_loop_degrees(std::numeric_limits<float>::quiet_NaN(),0)&&one.preparations==prep_count&&one.binding.loop_start()==old_first&&one.binding.loop_stop()==old_last);
    ElastikOriginalSampleFile invalid{};auto invalid_state=std::make_shared<ElastikOriginalFileOpenState>();invalid_state->file=&invalid;
    check("invalid-source-preserves-live-pair",!one.files.replace(invalid_state)&&one.files.current()==b&&registry.client_count()==6);
    MappingFileRuntime incomplete(registry,{nullptr,Hooks::is_cached,nullptr,nullptr,nullptr});
    check("incomplete-cache-hooks-rejected",!incomplete.replace(b)&&registry.client_count()==6);
    ProgramVoicePlayback voice{};check("voice-trigger-resolves-current-mapping-client",one.files.trigger(voice,one.binding,mapping,2,36,95,0));
    std::array<std::array<float,40>,2> samples{};float* output[]{samples[0].data()+4,samples[1].data()+4};
    for(auto& channel:samples)channel.fill(0.125f);
    auto result=one.files.render(voice,one.binding,mapping,output,2,32);bool exact=result.status==VoiceRenderStatus::Rendered&&result.frames_written==32;
    for(int c=0;c<2;++c)for(int i=0;i<32;++i)exact&=output[c][i]==MappingTestSample::value(1,c,i);
    check("voice-reads-current-cached-PCM-bit-exactly",exact);
    check("waiting-state-entered",one.binding.set_rendering(true));
    std::array<unsigned char,sizeof(voice)> before{};std::memcpy(before.data(),&voice,sizeof(voice));
    for(auto& channel:samples)channel.fill(0.125f);
    result=one.files.render(voice,one.binding,mapping,output,2,32);bool untouched=true;
    for(auto& channel:samples)for(float value:channel)untouched&=value==0.125f;
    check("waiting-leaves-voice-and-output-untouched",result.status==VoiceRenderStatus::Rendered&&result.frames_written==0&&std::memcmp(before.data(),&voice,sizeof(voice))==0&&untouched);
    check("waiting-rejects-new-trigger-and-release",!one.files.trigger(voice,one.binding,mapping,2,36,95,0)&&!one.files.release(voice,one.binding,mapping,2,64,0));
    check("waiting-state-resumes",one.binding.set_rendering(false));
    std::atomic<bool> worker_ok{true};std::thread worker([&](){for(int i=0;i<64;++i)if(!cacheB->pump())worker_ok=false;});
    exact=true;
    for(int block=0;block<64;++block){result=one.files.render(voice,one.binding,mapping,output,2,16);exact&=result.status==VoiceRenderStatus::Rendered&&result.frames_written==16;
        for(int c=0;c<2;++c)for(int i=0;i<16;++i)exact&=output[c][i]==MappingTestSample::value(1,c,32+block*16+i);}
    worker.join();check("worker-pump-and-mapped-voice-reads-share-lock",worker_ok&&exact);
    std::filesystem::remove(pathA);a.reset();check("other-mapping-retains-unlinked-source",!weakA.expired());
    check("clearing-other-mapping-drops-last-old-cache",two.update({},mapping)&&cacheA->statistics().cache_releases==1&&cacheA->statistics().timer_stops==1);
    cacheA.reset();check("registry-does-not-retain-unused-source",weakA.expired());
    check("separate-open-cleared",three.update({},mapping));same_path.reset();
    check("cached-mapping-clear-releases-usage-and-closes",one.update({},mapping)&&hooks.usages==0&&hooks.closes==1&&hooks.valid&&registry.client_count()==0&&cacheB->statistics().cache_releases==1);
    const auto saved_cursor=voice.loop.cursor;
    for(auto& channel:samples)channel.fill(0.125f);
    result=one.files.render(voice,one.binding,mapping,output,2,32);
    check("missing-client-leaves-active-voice-paused",result.status==VoiceRenderStatus::Rendered&&result.frames_written==0&&voice.loop.cursor==saved_cursor&&voice.active&&output[0][0]==0.125f);
    b.reset();cacheB.reset();check("last-runtime-and-cache-owners-release-source",weakB.expired());
    check("file-client-callbacks-succeeded",!one.error&&!two.error&&!three.error);
    {
        SampleClientRegistry guarded_registry;MappingFileTestHost guarded(guarded_registry);
        ProgramMapping loop=mapping;loop.loop.start_degree=300;loop.loop.stop_degree=60;
        ProgramVoicePlayback stale{};
        const bool start=guarded.update(MappingTestSample::make(257,0),loop)&&
            guarded.files.trigger(stale,guarded.binding,loop,2,36,95,0)&&guarded.update(MappingTestSample::make(97,1),loop);
        for(auto& channel:samples)channel.fill(0.125f);
        const auto rejected=guarded.files.render(stale,guarded.binding,loop,output,2,32);
        check("unsafe-wrapped-shrink-rejected-before-output-write",start&&rejected.status==VoiceRenderStatus::InvalidVoice&&rejected.frames_written==0&&output[0][0]==0.125f);
    }
    int passed=0;for(auto& c:checks)passed+=c.second;
    std::printf("{\"passed\":%d,\"total\":%zu,\"worker_pumps\":64,\"concurrent_voice_blocks\":64,\"checks\":[",passed,checks.size());
    for(size_t i=0;i<checks.size();++i)std::printf("%s{\"name\":\"%s\",\"passed\":%s}",i?",":"",checks[i].first,checks[i].second?"true":"false");
    std::puts("]}");return passed==int(checks.size())?0:1;
}
