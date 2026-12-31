#include "../src/OriginalFileClients.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <algorithm>

using namespace elastik_state;
struct Context {
    ElastikOriginalSampleFile file{};
    ElastikOriginalSampleCache cache{};
    ElastikOriginalCacheLifecycle life{};
    ElastikOriginalCacheLifecycle* owner=nullptr;
    std::array<ElastikOriginalCacheClient,512> records{};
    std::vector<std::array<int,4>> events;
    int query=0,frames=0,chunk=0,generation=0;
    FileClients clients;
    Context():clients(file,owner,{this,ensure,drop,refill,reference}){}
    void event(int a,int b=0){events.push_back({a,b,0,0});}
    static void ensure(void* p){auto& s=*static_cast<Context*>(p);s.event(1,++s.generation);
        s.cache={};s.records={};s.cache.clients=s.records.data();s.cache.frames=s.frames;s.cache.chunk_frames=s.chunk;
        s.life.cache=&s.cache;s.life.maximum_clients=512;s.file.cache=&s.cache;s.owner=&s.life;}
    static void drop(void* p){auto& s=*static_cast<Context*>(p);s.event(4);s.event(5);s.owner=nullptr;s.file.cache=nullptr;}
    static void refill(void* p){static_cast<Context*>(p)->event(3);}
    static void reference(void* p,int op,ElastikOriginalSampleFile*){static_cast<Context*>(p)->event(2,op);}
    static int frame_count(void* p){auto& s=*static_cast<Context*>(p);s.event(6,s.query);return s.query;}
};
static bool out(const void* p,size_t bytes){return std::fwrite(p,1,bytes,stdout)==bytes;}
static bool integer(int value){return out(&value,4);}
static int validation(){
    int passed=0;Context c;FileClient a,b;ElastikOriginalCacheClient sentinel{};
    a.ahead_window=&sentinel;initialize_file_client(a);passed+=a.ahead_window==&sentinel&&!a.file&&!a.read_window&&!a.first&&!a.count;
    passed+=!c.clients.release(a);passed+=!c.clients.prepare(a,0,1);passed+=!c.clients.invalidate(a);
    passed+=c.clients.acquire(a);passed+=!c.clients.acquire(a);
    c.life.maximum_clients=3;passed+=!c.clients.acquire(b);passed+=c.cache.client_count==2&&c.clients.clients().size()==1;
    passed+=c.clients.release(a);passed+=!c.clients.release(a);
    FileClientServices empty{};FileClients invalid(c.file,c.owner,empty);passed+=!invalid.acquire(b);
    return integer(passed)&&integer(1)?0:4;
}
static int run(const int* h){
    if(h[5]<0)return validation();
    Context c;c.file.known_frames=h[0];c.query=h[1];c.chunk=h[3];c.frames=h[4];c.file.sample_rate=44100;
    const ElastikOriginalSampleReader reader{&c,Context::frame_count,nullptr};c.file.reader=h[2]?&reader:nullptr;
    std::array<FileClient,16> objects{};
    for(int step=0;step<h[5];++step){
        int op[4];double time[2];if(std::fread(op,1,16,stdin)!=16||std::fread(time,1,16,stdin)!=16)return 2;
        if(op[1]<0||op[1]>=16)return 3;
        auto& client=objects[op[1]];bool result=true;
        switch(op[0]){
        case 1:result=c.clients.acquire(client);break;
        case 2:result=c.clients.release(client);break;
        case 3:result=c.clients.set_range(client,op[2],op[3],time[0],time[1]);break;
        case 4:result=c.clients.prepare(client,op[2],op[3],time[0],time[1]);break;
        case 5:result=c.clients.invalidate(client);break;
        case 6:result=c.clients.refresh_ahead(client,time[0],time[1]);break;
        case 7:c.file.reader=op[1]?&reader:nullptr;c.file.known_frames=op[2];c.query=op[3];break;
        default:return 3;
        }
        const int high=c.file.cache?c.cache.client_count:0;
        const int header[]{result,c.file.cache?1:0,high,int(c.clients.clients().size())};if(!out(header,sizeof(header)))return 4;
        for(auto* p:c.clients.clients())if(!integer(int(p-objects.data())))return 4;
        for(auto& o:objects){int row[]{o.file?1:0,o.read_window?int(o.read_window-c.records.data()):-1,
            o.ahead_window?int(o.ahead_window-c.records.data()):-1,o.first,o.count};if(!out(row,sizeof(row)))return 4;}
        for(int i=0;i<high;++i){const auto& r=c.records[i];int row[]{r.active,r.first_block,r.last_block};if(!out(row,sizeof(row)))return 4;}
    }
    return integer(int(c.events.size()))&&out(c.events.data(),c.events.size()*sizeof(c.events[0]))?0:4;
}
int main(){for(;;){int h[6];size_t n=std::fread(h,1,sizeof(h),stdin);if(!n&&std::feof(stdin))return 0;
    if(n!=sizeof(h))return 2;
    int result=run(h);if(result)return result;if(std::fflush(stdout))return 4;}}
