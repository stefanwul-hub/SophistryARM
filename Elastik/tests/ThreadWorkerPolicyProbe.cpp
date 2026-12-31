#include "../src/OriginalThreadRegistry.h"
#include "../src/OriginalRenderWorkerLoop.h"
#include <deque>
#include <map>
#include <vector>
#include <cstdio>
#include <cstring>

using namespace elastik_state;
static bool out(const void* p,size_t n){return !n||std::fwrite(p,1,n,stdout)==n;}
static int bits(std::uintptr_t v){const unsigned u=unsigned(v);int i;std::memcpy(&i,&u,4);return i;}
struct RegistryContext {
    std::deque<OriginalThreadState> objects;
    std::map<ThreadToken,OriginalThreadState*> tls;
    std::vector<std::array<int,4>> events;
    ThreadToken current=0;int centers=0;
    void event(int a,int b=0,int c=0,int d=0){events.push_back({a,b,c,d});}
    OriginalThreadState* object(int id){return id?&objects.at(size_t(id-1)):nullptr;}
    OriginalThreadState* make(){const int id=int(objects.size())+1;event(1,id);event(2,2000+id);
        objects.emplace_back();auto& t=objects.back();t.identity=id;t.pools=2000+id;return &t;}
    ThreadRegistryServices services(){return {this,
        [](void* p,ThreadToken){return static_cast<RegistryContext*>(p)->make();},
        [](void* p){auto& s=*static_cast<RegistryContext*>(p);auto* t=s.tls[s.current];s.event(3,bits(s.current),t?int(t->identity):0);return t;},
        [](void* p,OriginalThreadState* t){auto& s=*static_cast<RegistryContext*>(p);s.tls[s.current]=t;s.event(4,bits(s.current),t?int(t->identity):0);},
        [](void* p){auto& s=*static_cast<RegistryContext*>(p);const int c=++s.centers;s.event(5,c);return std::uintptr_t(c);},
        [](void* p,int kind,std::uintptr_t id){static_cast<RegistryContext*>(p)->event(6,kind,int(id));},
        [](void* p){static_cast<RegistryContext*>(p)->event(8);},
        [](void* p,OriginalThreadState& t){auto& s=*static_cast<RegistryContext*>(p);auto* cached=s.tls[s.current];s.event(7,int(t.identity),t.running,cached?int(cached->identity):0);}
    };}
};
static int registry_run(){
    int tls,n;if(std::fread(&tls,4,1,stdin)!=1||std::fread(&n,4,1,stdin)!=1)return 2;
    RegistryContext c;OriginalThreadRegistry registry(c.services());registry.tls_enabled=tls!=0;size_t previous=0;
    for(int step=0;step<n;++step){int op[4];if(std::fread(op,1,16,stdin)!=16)return 2;int result=0;
        const auto token=[](int v){return ThreadToken(static_cast<unsigned>(v));};
        switch(op[0]){
        case 1:{c.current=token(op[1]);auto* t=registry.current(c.current);result=t?int(t->identity):0;break;}
        case 2:{auto* t=registry.bind(token(op[1]));result=t?int(t->identity):0;break;}
        case 3:registry.remove(*c.object(op[1]));break;
        case 4:result=registry.count();break;
        case 5:{auto* t=registry.at(op[1]);result=t?int(t->identity):0;break;}
        case 6:result=int(registry.center(*c.object(op[1])));break;
        case 7:registry.cleanup(*c.object(op[1]));break;
        case 8:{auto& t=*c.object(op[1]);t.token=token(op[2]);c.current=t.token;registry.run_managed(t);break;}
        case 9:registry.tls_enabled=op[1]!=0;break;
        case 10:c.tls[token(op[1])]=c.object(op[2]);break;
        case 11:{auto* t=c.make();t->token=token(op[1]);result=int(t->identity);break;}
        case 12:c.object(op[1])->main=static_cast<int8_t>(op[2]);break;
        case 14:for(int i=0;i<op[1];++i){auto* t=registry.bind(token(op[2]+i));result=t?int(t->identity):0;}break;
        case 15:for(auto& t:c.objects)registry.cleanup(t);break;
        default:return 3;
        }
        const int h[]{result,registry.count(),int(c.objects.size()),registry.tls_enabled,int(c.events.size()-previous)};if(!out(h,sizeof(h)))return 4;
        for(int i=0;i<OriginalThreadRegistry::capacity;++i){const auto& s=registry.slots()[i];if(s.active){int row[]{i,bits(s.token),int(s.thread->identity)};if(!out(row,sizeof(row)))return 4;}}
        for(auto& t:c.objects){int row[]{bits(t.token),int(t.center),int(t.pools),t.main,t.running};if(!out(row,sizeof(row)))return 4;}
        if(c.events.size()>previous&&!out(c.events.data()+previous,(c.events.size()-previous)*sizeof(c.events[0])))return 4;
        previous=c.events.size();
    }
    return 0;
}
struct LoopContext {
    bool stop=false;int phase=0,limit=0,iteration=0;
    std::vector<std::array<int,4>> events;
    void event(int kind,int b=0,int c=0,int d=0){events.push_back({kind,b,c,d});if(kind==phase&&(kind==1||iteration==limit))stop=true;}
    RenderWorkerLoopServices services(){return {this,
        [](void* p){static_cast<LoopContext*>(p)->event(1);return std::uintptr_t(1);},
        [](void* p){return static_cast<LoopContext*>(p)->stop;},
        [](void* p){auto& s=*static_cast<LoopContext*>(p);++s.iteration;s.event(2);},
        [](void* p){static_cast<LoopContext*>(p)->event(3);},
        [](void* p,std::uintptr_t){static_cast<LoopContext*>(p)->event(4);},
        [](void* p,double seconds){int words[2];std::memcpy(words,&seconds,8);static_cast<LoopContext*>(p)->event(5,words[0],words[1],int(seconds*1000));},
        [](void* p){static_cast<LoopContext*>(p)->event(6);return std::uintptr_t(1);},
        [](void* p,std::uintptr_t t){static_cast<LoopContext*>(p)->event(7,int(t));},
        [](void* p,std::uintptr_t){static_cast<LoopContext*>(p)->event(8);}
    };}
};
static int loop_run(){int h[5];if(std::fread(h,1,sizeof(h),stdin)!=sizeof(h))return 2;LoopContext c;c.stop=h[0]!=0;c.phase=h[1];c.limit=h[2];
    if(!run_original_render_worker(c.services()))return 3;
    int header[]{original_render_worker_count(h[3]!=0,h[4]),int(c.events.size())};
    return out(header,sizeof(header))&&out(c.events.data(),c.events.size()*sizeof(c.events[0]))?0:4;}
static int validation(){int passed=0;OriginalThreadRegistry invalid({});OriginalThreadState unattached;passed+=!invalid.bind(1);passed+=!invalid.current(1);passed+=!invalid.run_managed(unattached);
    passed+=!run_original_render_worker({});RegistryContext c;OriginalThreadRegistry r(c.services());r.tls_enabled=true;
    for(int i=0;i<1024;++i)r.bind(unsigned(i));
    c.current=9999;passed+=!r.current(c.current);passed+=r.count()==1024;
    int result[]{passed,1};return out(result,8)?0:4;}
int main(){for(;;){int mode;const auto n=std::fread(&mode,4,1,stdin);if(!n&&std::feof(stdin))return 0;if(n!=1)return 2;
    const int result=mode==0?validation():mode==1?registry_run():mode==2?loop_run():3;if(result)return result;if(std::fflush(stdout))return 4;}}
