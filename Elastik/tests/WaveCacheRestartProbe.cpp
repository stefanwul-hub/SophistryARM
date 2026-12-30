#include "DiskRenderCacheIntegration.h"
#include <array>
#include <fstream>
#include <iostream>

namespace {
using namespace elastik_state;
struct Directory {
    std::filesystem::path path=elastik_test::DiskRenderCacheIntegration::temporary_directory();
    ~Directory(){std::error_code e;std::filesystem::remove_all(path,e);}
};
struct Source {
    int count=16;
    ElastikOriginalSampleReader reader{this,frames,read};
    ElastikOriginalSampleFile file{};
    Source(){file.channel_format=2;file.sample_rate=44100;file.sample_format=0x44;file.reader=&reader;file.lock=file.unlock=lock;}
    static int frames(void* p){return static_cast<Source*>(p)->count;}
    static void lock(void*){}
    static bool read(void* p,float* const* outputs,int first,int count){
        if(first<0||count<0||first+count>frames(p))return false;
        for(int c=0;c<2;++c)if(outputs[c])for(int i=0;i<count;++i)outputs[c][i]=c?-0.5f:0.25f;
        return true;
    }
};
struct Checks {
    std::vector<std::pair<const char*,bool>> cases;
    void add(const char* name,bool passed){cases.emplace_back(name,passed);}
    int finish(){
        int passed=0;std::cout<<"{\"checks\":[";
        for(std::size_t i=0;i<cases.size();++i){if(i)std::cout<<',';std::cout<<"{\"case\":\""<<cases[i].first<<"\",\"passed\":"<<(cases[i].second?"true":"false")<<'}';passed+=cases[i].second;}
        std::cout<<"],\"passed\":"<<passed<<",\"total\":"<<cases.size()<<"}\n";return passed==int(cases.size())?0:2;
    }
};
bool pcm(const OpenedSample& sample){
    if(!sample||elastik_original_file_frame_count(sample->file)!=16)return false;
    std::array<float,16> a{},b{};float* out[]{a.data(),b.data()};
    if(!elastik_original_read_file_channels(sample->file,out,0,16))return false;
    for(int i=0;i<16;++i)if(a[i]!=0.25f||b[i]!=-0.5f)return false;
    return true;
}
int process_phase(std::string_view mode,const std::filesystem::path& root){
    const auto a=root/"separate.WAV",b=root/"nested"/"B.WAVE";
    if(mode=="--write"){
        std::filesystem::create_directory(root/"nested");Source source;
        const bool ok=write_rendered_wave_file(a,source.file)==WaveWriteStatus::Complete&&write_rendered_wave_file(b,source.file)==WaveWriteStatus::Complete;
        std::cout<<"{\"written_files\":"<<(ok?2:0)<<"}\n";return ok?0:2;
    }
    if(mode=="--read"){
        elastik_test::RenderCacheIntegration runtime;WaveCacheFiles files;
        RenderCache cache(root.u16string(),runtime,files.platform(),1024);
        RenderCacheDirectory index(cache,files.directory_platform());
        const bool ok=index.rebuild()&&runtime.entries.size()==2&&pcm(cache.lookup(u"/separate.WAV"))&&pcm(cache.lookup(u"/nested/B.WAVE"));
        std::cout<<"{\"indexed_files\":"<<runtime.entries.size()<<",\"pcm_matches\":"<<(ok?"true":"false")<<",\"accounted_bytes\":"<<int(cache.accounted_mebibytes()*1048576.0)<<"}\n";return ok?0:2;
    }
    return 2;
}
}
int main(int argc,char** argv){
    if(argc==3)return process_phase(argv[1],std::filesystem::path(argv[2]));
    if(argc!=1)return 2;
    Checks checks;Directory directory;Source source;
    const auto root=directory.path;
    const auto a=root/"A.WAV",sub=root/std::filesystem::path(u"échantillons"),b=sub/"B.WaVe";
    std::filesystem::create_directory(sub);
    checks.add("write two physical render files",write_rendered_wave_file(a,source.file)==WaveWriteStatus::Complete&&write_rendered_wave_file(b,source.file)==WaveWriteStatus::Complete);
    checks.add("write non-audio-extension WAVE",write_rendered_wave_file(root/"ignored.bin",source.file)==WaveWriteStatus::Complete);
    source.count=0;checks.add("write original zero-frame WAVE",write_rendered_wave_file(root/"empty.wav",source.file)==WaveWriteStatus::Complete);source.count=16;
    {std::ofstream f(root/"broken.wav",std::ios::binary);f<<"not a WAVE file";}
    {std::ofstream f(root/"notes.txt",std::ios::binary);f<<"numeric test cache";}
    std::filesystem::create_directory(root/"empty-directory");
    std::error_code link_error;std::filesystem::create_symlink(a,root/"alias.wav",link_error);
    checks.add("create isolated test symbolic link",!link_error);
    int preference_writes=0;
    WaveCacheFiles files(&preference_writes,nullptr,[](void* p,std::u16string_view){++*static_cast<int*>(p);});
    {
        elastik_test::RenderCacheIntegration runtime;
        RenderCache cache(root.u16string(),runtime,files.platform(),0);
        RenderCacheDirectory index(cache,files.directory_platform());
        checks.add("scan only two supported nonempty WAVE files",index.rebuild()&&runtime.entries.size()==2);
        checks.add("no automatic quota eviction during scan",std::filesystem::exists(a)&&std::filesystem::exists(b)&&cache.accounted_mebibytes()==double(2*(44+16*2*4))/1048576.0);
        checks.add("reopened PCM from scanned Unicode path",pcm(cache.lookup(u"/échantillons/B.WaVe")));
        checks.add("zero-frame parser refusal omitted from index",!cache.lookup(u"/empty.wav"));
        checks.add("non-audio and symlink omitted from index",!cache.lookup(u"/ignored.bin")&&!cache.lookup(u"/alias.wav"));
    }
    // Fresh tables, controller and file services reuse only the filesystem.
    elastik_test::RenderCacheIntegration runtime;
    WaveCacheFiles reopened_files;
    RenderCache cache(root.u16string(),runtime,reopened_files.platform(),1024);
    RenderCacheDirectory index(cache,reopened_files.directory_platform((root/"fallback").u16string()));
    checks.add("fresh controller rediscovers both files",index.rebuild()&&runtime.entries.size()==2);
    const auto first=cache.lookup(u"/A.WAV"),second=cache.lookup(u"/échantillons/B.WaVe");
    checks.add("fresh controller reopens identical PCM",pcm(first)&&pcm(second));
    checks.add("retain then manual clear protects used file",cache.retain_path(a.u16string())&&index.clear_unused()&&std::filesystem::exists(a)&&runtime.entries.size()==1);
    checks.add("manual clear removes fresh unused render and empty directory",!std::filesystem::exists(b)&&!std::filesystem::exists(sub)&&!std::filesystem::exists(root/"empty-directory"));
    checks.add("manual clear removes unindexed non-audio and rejected files",!std::filesystem::exists(root/"notes.txt")&&!std::filesystem::exists(root/"ignored.bin")&&!std::filesystem::exists(root/"broken.wav")&&!std::filesystem::exists(root/"empty.wav"));
    checks.add("unlinked sample snapshot remains readable",pcm(second));
    checks.add("release permits removal and corrects accounted total",cache.release_path(a.u16string())&&index.clear_unused()&&!std::filesystem::exists(a)&&runtime.entries.empty()&&cache.accounted_mebibytes()==0.0);
    checks.add("manual clear keeps cache root",std::filesystem::is_directory(root));
    const auto next=root/"new-cache";
    RenderCacheDirectory change(cache,files.directory_platform((root/"fallback").u16string()));
    checks.add("retarget creates directory and stores preference",change.set_directory(next.u16string())&&std::filesystem::is_directory(next)&&files.requested_directory()==std::optional<std::u16string>(next.u16string())&&preference_writes==1);
    checks.add("default directory comes from explicit host binding",change.set_directory(std::nullopt)&&change.path()==(root/"fallback").u16string()&&std::filesystem::is_directory(root/"fallback")&&preference_writes==2);
    {std::ofstream f(root/"blocker");f<<"directory creation failure fixture";}
    WaveCacheFiles blocked;
    RenderCacheDirectory cannot_default(cache,blocked.directory_platform((root/"blocker"/"child").u16string()));
    checks.add("default creation failure preserves root and preference",!cannot_default.set_directory(std::nullopt)&&cannot_default.path()==(root/"fallback").u16string()&&!blocked.requested_directory());
    return checks.finish();
}
