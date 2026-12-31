#include "MappingFileTestHost.h"
#include <cstdio>

namespace {
using namespace elastik_state;
using namespace elastik_test;
template<class T>bool write(T v){return std::fwrite(&v,sizeof(v),1,stdout)==1;}
bool ramp(const ElastikOriginalRamp& r){return write(r.target)&&write(r.current)&&write(r.step);}
bool snapshot(const ProgramVoicePlayback& v){const auto& s=v.loop.chunk;
    if(!write(uint8_t(v.active))||!write(uint8_t(s.released))||!write(v.loop.cursor)||!write(v.leading_frames)||
       !write(s.loop_start)||!write(s.loop_stop)||!write(v.loop.length))return false;
    for(const auto* ramps:{v.gain,s.fade_in,s.fade_out})if(!ramp(ramps[0])||!ramp(ramps[1]))return false;
    return ramp(v.attack)&&ramp(v.release);
}
bool run(const int* h){
    std::string raw(h[0],'\0');if(std::fread(raw.data(),1,raw.size(),stdin)!=raw.size())return false;
    auto decoded=decode_program_state(raw);if(!decoded.program||decoded.program->mappings.size()!=1)return false;
    auto mapping=decoded.program->mappings.front();SampleClientRegistry registry;MappingFileTestHost host(registry);
    auto source=MappingTestSample::make(h[1],0);if(!host.update(source,mapping))return false;
    ProgramVoicePlayback voice{};voice.leading_frames=h[3];
    voice.attack=h[4]?ElastikOriginalRamp{1,0,0.125f}:ElastikOriginalRamp{};
    voice.release=h[5]?ElastikOriginalRamp{0,1,-0.00390625f}:ElastikOriginalRamp{};
    voice.loop.chunk.released=h[6];voice.loop.chunk.fade_in[1]={0.75f,0.125f,0.0625f};voice.loop.chunk.fade_out[1]={1,0.25f,0.125f};
    voice.gain[0].current=0.25f;voice.gain[1].current=0.75f;
    if(configure_program_voice(voice.loop,mapping,*source->file,h[2])!=VoiceLoopStatus::Ready)return false;
    for(int step=0;step<h[7];++step){
        int op[4];float degree[2];if(std::fread(op,1,16,stdin)!=16||std::fread(degree,1,8,stdin)!=8)return false;
        if(op[0]==1){const int frames=op[1];std::vector<std::vector<float>> audio(h[2],std::vector<float>(frames+8,0.125f));
            std::vector<float*> outputs;for(auto& channel:audio)outputs.push_back(channel.data()+4);
            const auto result=host.files.render(voice,host.binding,mapping,outputs.data(),h[2],frames);
            if(!write(result.status)||!write(result.frames_written)||!snapshot(voice))return false;
            for(auto& channel:audio)if(std::fwrite(channel.data(),4,channel.size(),stdout)!=channel.size())return false;
        }else if(op[0]==2){source=MappingTestSample::make(op[1],op[2]);if(!host.update(source,mapping))return false;
        }else if(op[0]==3){if(!host.binding.set_rendering(op[1]!=0))return false;
        }else if(op[0]==4){if(!host.update({},mapping))return false;
        }else if(op[0]==5){mapping.loop.start_degree=degree[0];mapping.loop.stop_degree=degree[1];if(!host.binding.set_loop_degrees(degree[0],degree[1]))return false;
        }else return false;
        if(host.error)return false;
    }
    return true;
}
}
int main(){for(;;){int h[8];const auto n=std::fread(h,1,sizeof(h),stdin);if(!n&&std::feof(stdin))return 0;
    if(n!=sizeof(h)||!run(h)||std::fflush(stdout))return 2;}}
