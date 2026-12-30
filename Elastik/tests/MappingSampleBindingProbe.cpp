#include "../src/OriginalMappingSampleBinding.h"

#include <array>
#include <cstdio>
#include <limits>
#include <map>

namespace {
using namespace elastik_state;
struct Sample {
    ElastikOriginalFileOpenState open{};
    ElastikOriginalSampleFile file{};
    explicit Sample(int frames) { file.known_frames=frames; file.channel_format=2; file.sample_rate=44100; open.file=&file; }
};
struct Fixture {
    std::array<OpenedSample,5> samples{};
    std::map<int,int> ready;
    std::vector<std::array<int,4>> events;
    int pending=0;
    static std::u16string key(int id) { return id==1?u"/A":id==2?u"/B":u""; }
    static int key_id(std::u16string_view key) { return key==u"/A"?1:key==u"/B"?2:3; }
    Fixture() {
        constexpr int frames[]{0,513,1024,1,0};
        for (int id=1;id<=4;++id) {auto sample=std::make_shared<Sample>(frames[id]);samples[id]=OpenedSample(sample,&sample->open);}
    }
    int file_id(const OpenedSample& sample) const {
        for (int id=1;id<=4;++id) if(sample==samples[id])return id;
        return 0;
    }
    static OpenedSample request(void* c,MappingSampleBinding& binding,std::u16string_view key) {
        auto& self=*static_cast<Fixture*>(c);const int id=key_id(key);self.events.push_back({1,id,0,0});
        const int file=self.ready[id];if(file)return self.samples[file];
        detach(c,binding);self.pending=id;binding.set_rendering(true);return {};
    }
    static void detach(void* c,MappingSampleBinding& binding) {
        auto& self=*static_cast<Fixture*>(c);self.events.push_back({2,0,0,0});
        if(self.pending){self.pending=0;binding.set_rendering(false);}
    }
    static OpenedSample lookup(void* c,std::u16string_view key) {
        auto& self=*static_cast<Fixture*>(c);const int id=key_id(key),file=self.ready[id];self.events.push_back({3,id,file,0});return self.samples[file];
    }
    static void observe(void* c,MappingSampleBinding&,bool enabled) {
        static_cast<Fixture*>(c)->events.push_back({4,int(enabled),0,0});
    }
    static void replace(void* c,MappingSampleBinding&,const OpenedSample& old_sample,const OpenedSample& new_sample) {
        auto& self=*static_cast<Fixture*>(c);self.events.push_back({5,self.file_id(old_sample),self.file_id(new_sample),0});
    }
    static void changed(void* c,MappingSampleBinding& binding) {
        auto& self=*static_cast<Fixture*>(c);self.events.push_back({6,self.file_id(binding.active_sample()),0,0});
    }
    MappingSampleServices services() { return {this,request,detach,lookup,observe,replace,changed}; }
};
template<class T>bool write(T value){return std::fwrite(&value,sizeof(value),1,stdout)==1;}
bool snapshot(const MappingSampleBinding& binding,const Fixture& fixture) {
    const int fields[]{int(binding.rendering()),fixture.file_id(binding.active_sample()),binding.loop_start(),binding.loop_stop(),
                       binding.cached_key()?Fixture::key_id(*binding.cached_key()):0,fixture.pending};
    return std::fwrite(fields,sizeof(int),6,stdout)==6 && write(int(fixture.events.size())) &&
        (fixture.events.empty() ||
         std::fwrite(fixture.events.data(),sizeof(std::array<int,4>),fixture.events.size(),stdout)==fixture.events.size());
}
bool validation() {
    Fixture fixture;MappingSampleBinding bad({});int passed=0;
    MappingSampleInput input{};input.prepared.plan.kind=SampleTransformKind::Direct;input.prepared.source.sample=fixture.samples[1];
    passed+=!bad.update(input);passed+=!bad.set_rendering(true);
    MappingSampleBinding binding(fixture.services());if(!binding.update(input))return false;
    const auto active=binding.active_sample();const auto events=fixture.events;
    for(float degree:{-1.0f,361.0f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}) {
        input.start_degree=degree;passed+=!binding.update(input);
        input.start_degree=0;input.stop_degree=degree;passed+=!binding.update(input);input.stop_degree=0;
    }
    input.start_degree=0;input.prepared.plan.kind=SampleTransformKind::Invalid;passed+=!binding.update(input);
    input.prepared.plan.kind=static_cast<SampleTransformKind>(123);passed+=!binding.update(input);
    return write(passed) && write(int(active==binding.active_sample() && events==fixture.events));
}
bool run(int count) {
    if(count==0)return validation();
    if(count<0||count>128)return false;
    Fixture fixture;MappingSampleBinding binding(fixture.services());if(!snapshot(binding,fixture))return false;
    for(int i=0;i<count;++i) {
        int args[4];float degrees[2];
        if(std::fread(args,sizeof(int),4,stdin)!=4||std::fread(degrees,sizeof(float),2,stdin)!=2)return false;
        if(args[0]==0) {
            if(args[1]<0||args[1]>1||args[2]<0||args[2]>3||args[3]<0||args[3]>4)return false;
            MappingSampleInput input{};input.prepared.plan.kind=args[1]?SampleTransformKind::Render:SampleTransformKind::Direct;
            input.prepared.source.sample=fixture.samples[args[3]];
            if(args[2])input.prepared.render_cache_key=Fixture::key(args[2]);
            input.start_degree=degrees[0];input.stop_degree=degrees[1];if(!binding.update(std::move(input)))return false;
        } else if(args[0]==1) {
            if(!binding.set_rendering(bool(args[1])))return false;
        } else if(args[0]==2) {
            if(!binding.notification(args[1]?u"renderingReady":u"other"))return false;
        } else if(args[0]==3) {
            if(args[1]<1||args[1]>3||args[2]<0||args[2]>4)return false;
            fixture.ready[args[1]]=args[2];if(fixture.pending==args[1])fixture.pending=0;
        } else if(args[0]==4) {
            if(args[1]<1||args[1]>3)return false;
            fixture.ready.erase(args[1]);
        }
        else return false;
        if(!snapshot(binding,fixture))return false;
    }
    return true;
}
}
int main(){int count;if(std::fread(&count,sizeof(count),1,stdin)!=1)return 2;return run(count)&&std::fflush(stdout)==0?0:2;}
