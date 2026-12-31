#pragma once
#include "../src/MappingFileRuntime.h"
#include <cstring>

namespace elastik_test {
using namespace elastik_state;
struct MappingTestSample {
    int frames,profile;
    ElastikOriginalSampleReader reader{this,frame_count,read};
    ElastikOriginalSampleFile file{};
    ElastikOriginalFileOpenState opened{};
    MappingTestSample(int n,int p):frames(n),profile(p){
        file.known_frames=n;file.channel_format=2;file.sample_rate=44100;
        file.reader=&reader;file.lock=file.unlock=lock;opened.file=&file;
    }
    static int frame_count(void* p){return static_cast<MappingTestSample*>(p)->frames;}
    static void lock(void*){}
    static float value(int profile,int channel,int frame){
        const unsigned n=(unsigned(frame)*73u+unsigned(channel)*1009u+unsigned(profile)*8191u)%32768u;
        return float(int(n)-16384)/32768.0f;
    }
    static bool read(void* p,float* const* outputs,int first,int count){auto& s=*static_cast<MappingTestSample*>(p);
        if(first<0||count<0||first>s.frames||count>s.frames-first)return false;
        for(int channel=0;channel<2;++channel)if(outputs[channel])for(int i=0;i<count;++i)outputs[channel][i]=value(s.profile,channel,first+i);
        return true;
    }
    static OpenedSample make(int frames,int profile){auto owner=std::make_shared<MappingTestSample>(frames,profile);return OpenedSample(owner,&owner->opened);}
};
struct MappingFileTestHost {
    MappingFileRuntime files;
    MappingSampleBinding binding;
    bool error=false;
    int replacements=0,preparations=0,changes=0;
    MappingFileTestHost(SampleClientRegistry& registry,MappingFileHooks hooks={}):files(registry,hooks),binding(services()){}
    static MappingFileTestHost& self(void* p){return *static_cast<MappingFileTestHost*>(p);}
    static OpenedSample request(void*,MappingSampleBinding&,std::u16string_view){return {};}
    static void detach(void*,MappingSampleBinding&){}
    static OpenedSample lookup(void*,std::u16string_view){return {};}
    static void observe(void*,MappingSampleBinding&,bool){}
    static void replace(void* p,MappingSampleBinding&,const OpenedSample&,const OpenedSample& next){auto& s=self(p);++s.replacements;s.error|=!s.files.replace(next);}
    static void prepare(void* p,MappingSampleBinding&,int first,int last){auto& s=self(p);++s.preparations;s.error|=!s.files.adjust(first,last);}
    static void changed(void* p,MappingSampleBinding&){++self(p).changes;}
    MappingSampleServices services(){return {this,request,detach,lookup,observe,replace,changed,prepare};}
    bool update(OpenedSample sample,const ProgramMapping& mapping){
        MappingSampleInput input{};input.prepared.plan.kind=SampleTransformKind::Direct;input.prepared.source.sample=std::move(sample);
        input.start_degree=mapping.loop.start_degree;input.stop_degree=mapping.loop.stop_degree;
        return binding.update(std::move(input))&&!error;
    }
};
} // namespace elastik_test
