#include "../src/CachedSampleFile.h"
#include "../src/OriginalWaveFile.h"
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <thread>

using namespace elastik_state;
struct Source {
    std::array<std::vector<float>,2> values;
    ElastikOriginalSampleReader reader{this,frames,read};
    ElastikOriginalSampleFile file{};
    Source(){for(int c=0;c<2;++c)for(int i=0;i<65003;++i)values[c].push_back(float((i*73+c*1009)%32768-16384)/32768.0f);
        file.channel_format=2;file.sample_rate=44100;file.reader=&reader;file.lock=file.unlock=lock;}
    static int frames(void*){return 65003;}
    static void lock(void*){}
    static bool read(void* p,float* const* outputs,int first,int count){auto& s=*static_cast<Source*>(p);
        if(first<0||count<0||first>65003||count>65003-first)return false;
        for(int c=0;c<2;++c)if(outputs[c])std::memcpy(outputs[c],s.values[c].data()+first,size_t(count)*4);
        return true;}
};
struct Directory {
    std::filesystem::path path;
    Directory():path(std::filesystem::temp_directory_path()/std::filesystem::path("elastik-client-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))){
        if(!std::filesystem::create_directory(path))std::terminate();}
    ~Directory(){std::error_code e;std::filesystem::remove_all(path,e);}
};
int main(){
    std::vector<std::pair<const char*,bool>> checks;
    const auto check=[&](const char* name,bool result){checks.emplace_back(name,result);};
    check("null-source-rejected",!CachedSampleFile::create({}));
    Source source;ElastikOriginalFileOpenState borrowed{};borrowed.file=&source.file;
    const auto borrowed_source=[&](){return OpenedSample(&borrowed,[](ElastikOriginalFileOpenState*){});};
    auto invalid=source.file;borrowed.file=&invalid;invalid.reader=nullptr;
    check("closed-source-rejected",!CachedSampleFile::create(borrowed_source()));
    invalid=source.file;invalid.lock=nullptr;check("missing-lock-rejected",!CachedSampleFile::create(borrowed_source()));
    invalid=source.file;invalid.known_frames=std::numeric_limits<int>::max();check("PCM-size-overflow-rejected",!CachedSampleFile::create(borrowed_source()));
    invalid=source.file;invalid.channel_format=9;check("channel-limit-rejected",!CachedSampleFile::create(borrowed_source()));
    invalid=source.file;invalid.sample_format=0x777;check("unknown-format-rejected",!CachedSampleFile::create(borrowed_source()));
    invalid=source.file;invalid.sample_rate=std::numeric_limits<double>::quiet_NaN();check("invalid-rate-rejected",!CachedSampleFile::create(borrowed_source()));
    invalid=source.file;invalid.separate_channel_readers=1;check("missing-paired-readers-rejected",!CachedSampleFile::create(borrowed_source()));
    Directory directory;const auto path=directory.path/"source.wav";
    check("real-WAVE-written",write_rendered_wave_file(path,source.file)==WaveWriteStatus::Complete);
    auto opened=open_rendered_wave_file(path);check("real-WAVE-opened",bool(opened.sample));
    if(!opened.sample)return 2;
    std::weak_ptr<ElastikOriginalFileOpenState> weak=opened.sample;
    auto cached=CachedSampleFile::create(opened.sample);check("cached-source-created",bool(cached));if(!cached)return 2;
    opened.sample.reset();check("source-owned-and-metadata-isolated",!weak.expired()&&!weak.lock()->file->cache&&!cached->file().cache);
    check("no-timer-before-first-client",!cached->pump());
    auto a=cached->acquire(),b=cached->acquire();auto stats=cached->statistics();
    check("two-clients-four-records-one-timer",a&&b&&stats.clients==2&&stats.active_records==4&&stats.record_high_water==4&&stats.timer_starts==1&&stats.cache_creations==1);
    if(!a||!b)return 2;
    std::array<float,32> output;output.fill(123);
    const bool miss=a->read(output.data(),0,17,32);
    check("cache-miss-zeros-and-requests-without-refill",!miss&&output==std::array<float,32>{}&&cached->statistics().refills==0);
    check("explicit-timer-callback-refills",cached->pump());
    check("cached-read-bit-exact",a->read(output.data(),0,17,32)&&std::memcmp(output.data(),source.values[0].data()+17,128)==0);
    std::array<float,27> across{};
    check("prepare-crosses-cache-blocks",b->prepare(16379,27)&&b->read(across.data(),1,16379,27)&&std::memcmp(across.data(),source.values[1].data()+16379,108)==0);
    check("ahead-range-and-invalidate",a->set_range(32765,9,100,0.01)&&a->invalidate());
    check("release-one-keeps-ahead-record",a->release()&&cached->statistics().active_records==3&&cached->statistics().clients==1&&cached->statistics().timer_stops==0);
    auto c=cached->acquire();stats=cached->statistics();
    check("read-record-reused-ahead-record-extends",c&&stats.active_records==5&&stats.record_high_water==5);
    b.reset();c.reset();stats=cached->statistics();
    check("last-client-stops-and-drops-cache",stats.clients==0&&stats.active_records==0&&stats.cache_releases==1&&stats.timer_stops==1&&!cached->file().cache&&!cached->pump());
    a.reset();auto d=cached->acquire();stats=cached->statistics();
    check("fresh-cache-after-reacquire",d&&stats.cache_creations==2&&stats.timer_starts==2&&stats.record_high_water==2&&stats.active_records==2);
    if(!d)return 2;
    check("all-blocks-prepared",d->prepare(0,65003));
    std::atomic<bool> worker_ok{true};
    std::thread worker([&](){for(int i=0;i<512;++i)if(!cached->pump())worker_ok=false;});
    bool exact=true;
    for(int i=0;i<512;++i){const int first=(i*127)%64000;
        exact=exact&&d->read(output.data(),i%2,first,32)&&std::memcmp(output.data(),source.values[i%2].data()+first,128)==0;}
    worker.join();check("worker-pump-and-owner-reads-serialized",worker_ok&&exact&&cached->statistics().refills==518);
    std::filesystem::remove(path);cached.reset();
    check("client-retains-unlinked-source-after-container-release",!weak.expired()&&d->read(output.data(),1,42,32)&&std::memcmp(output.data(),source.values[1].data()+42,128)==0);
    check("low-level-handle-valid-under-client-lock",[&](){auto guard=d->lock();const auto handle=d->handle();
        return guard.owns_lock()&&handle.file&&handle.client&&!handle.direct;}());
    d.reset();check("last-lease-releases-source",weak.expired());
    int passed=0;for(auto& c:checks)passed+=c.second;
    std::printf("{\"passed\":%d,\"total\":%zu,\"worker_pumps\":512,\"cached_reads_during_worker\":512,\"checks\":[",passed,checks.size());
    for(size_t i=0;i<checks.size();++i)std::printf("%s{\"name\":\"%s\",\"passed\":%s}",i?",":"",checks[i].first,checks[i].second?"true":"false");
    std::puts("]}");return passed==int(checks.size())?0:1;
}
