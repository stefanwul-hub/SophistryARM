#include "../src/OriginalMappingFileClients.h"
#include <array>
#include <vector>
#include <cstdio>
#include <cstring>
#include <exception>

using namespace elastik_state;
struct Context {
    struct File {int frames=0;double rate=0;};
    std::array<File,5> files{};
    std::array<int,1024> client_files{};
    std::vector<std::array<int,4>> events;
    int count=0,cached=0,flip_file=0,flip_value=0;
    bool available=true,waiting=false;
    void event(int a,int b=0,int c=0,int d=0){events.push_back({a,b,c,d});}
    MappingFileClientServices services(){return {this,
        [](void* p){auto& s=*static_cast<Context*>(p);s.event(1,s.available);return s.available;},
        [](void* p,ClientIdentity c){return FileIdentity(static_cast<Context*>(p)->client_files[c]);},
        [](void* p,FileIdentity f){auto& s=*static_cast<Context*>(p);const bool result=s.cached&(1<<(f-1));s.event(2,int(f),result);
            if(s.flip_file==int(f)){if(s.flip_value)s.cached|=1<<(f-1);else s.cached&=~(1<<(f-1));s.flip_file=0;}return result;},
        [](void* p,int op,FileIdentity f){static_cast<Context*>(p)->event(op==1?4:5,int(f));},
        [](void* p,FileIdentity f){static_cast<Context*>(p)->event(3,int(f));},
        [](void* p,FileIdentity f){auto& s=*static_cast<Context*>(p);const int c=++s.count;s.client_files[c]=int(f);s.event(6,int(f),c);return ClientIdentity(c);},
        [](void* p,FileIdentity f,ClientIdentity c){auto& s=*static_cast<Context*>(p);s.event(8,int(f),int(c));s.client_files[c]=0;},
        [](void* p,int op,int kind,std::uintptr_t id){static_cast<Context*>(p)->event(7,op,kind,int(id));},
        [](void* p,FileIdentity f){return static_cast<Context*>(p)->files[f].frames;},
        [](void* p,FileIdentity f){return static_cast<Context*>(p)->files[f].rate;},
        [](void* p,ClientIdentity c,int first,int count,double before,double after){if(before!=100||after!=100)std::terminate();static_cast<Context*>(p)->event(9,int(c),first,count);},
        [](void* p,ClientIdentity c,int first,int count,double before,double after){if(before!=100||after!=100)std::terminate();static_cast<Context*>(p)->event(10,int(c),first,count);},
        [](void* p,int first,int last){static_cast<Context*>(p)->event(11,first,last);}
    };}
};
static bool out(const void* p,size_t n){return !n||std::fwrite(p,1,n,stdout)==n;}
static int bits(unsigned v){int i;std::memcpy(&i,&v,4);return i;}
static int cvtt(double x){return x>=-2147483648.0&&x<2147483648.0?int(x):bits(0x80000000u);}
static int run(int operations){
    if(operations==0){MappingFileClients invalid({});int result[]{!invalid.replace(0)+!invalid.adjust(0,1),1};return out(result,8)?0:4;}
    Context s;for(int f=1;f<=4;++f)if(std::fread(&s.files[f].frames,4,1,stdin)!=1||std::fread(&s.files[f].rate,8,1,stdin)!=1)return 2;
    MappingFileClients mapping(s.services());int first=-1,last=-1;size_t previous=0;
    for(int step=0;step<operations;++step){
        int op[4];float degrees[2];if(std::fread(op,1,16,stdin)!=16||std::fread(degrees,1,8,stdin)!=8)return 2;
        switch(op[0]){
        case 1:{if(!mapping.replace(op[1]))return 3;
            const int file=s.client_files[mapping.primary()];if(file){const int frames=s.files[file].frames;
                const auto bound=[frames](float degree,int fallback){return degree==0||degree==360?fallback:cvtt((double(frames)*double(degree))/360.0);};
                const int start=bound(degrees[0],0);int stop=bound(degrees[1],bits(unsigned(frames)-1));
                if(start==stop)stop=start==0?bits(unsigned(frames)-1):bits(unsigned(start)-1);
                if(!mapping.adjust(start,stop))return 3;
                first=start;last=stop;}break;}
        case 2:if(!mapping.adjust(op[1],op[2]))return 3;break;
        case 3:s.available=op[1]!=0;break;
        case 4:s.cached=op[1];break;
        case 5:s.flip_file=op[1];s.flip_value=op[2];break;
        case 6:s.files[op[1]]={op[2],double(degrees[0])};break;
        case 7:s.waiting=op[1]!=0;break;
        default:return 3;
        }
        const int row[]{int(mapping.primary()),int(mapping.secondary()),s.client_files[mapping.primary()],first,last,
            s.waiting,s.waiting?0:int(mapping.primary()),s.count,int(s.events.size()-previous)};
        if(!out(row,sizeof(row))||(s.events.size()>previous&&!out(s.events.data()+previous,(s.events.size()-previous)*sizeof(s.events[0]))))return 4;
        previous=s.events.size();
    }
    return 0;
}
int main(){for(;;){int n;const auto got=std::fread(&n,4,1,stdin);if(!got&&std::feof(stdin))return 0;if(got!=1||n<0)return 2;
    const int result=run(n);if(result)return result;if(std::fflush(stdout))return 4;}}
