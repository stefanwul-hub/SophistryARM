#include "OriginalMappingFileClients.h"

namespace elastik_state {
namespace {
int bits(unsigned v)noexcept{int i;__builtin_memcpy(&i,&v,4);return i;}
int add(int a,int b)noexcept{return bits(unsigned(a)+unsigned(b));}
int sub(int a,int b)noexcept{return bits(unsigned(a)-unsigned(b));}
int cvtt(double x)noexcept{return x>=-2147483648.0&&x<2147483648.0?int(x):bits(0x80000000u);}
}
bool MappingFileClients::valid()const noexcept{
    return s_.cache_available&&s_.client_file&&s_.is_cached&&s_.usage&&s_.close&&s_.acquire&&s_.release&&
        s_.reference&&s_.frames&&s_.rate&&s_.prepare&&s_.range&&s_.diagnostic;
}
void MappingFileClients::assign(int index,ClientIdentity next){
    auto& old=clients_[index];if(old==next)return;
    if(old)s_.reference(s_.context,2,2,old);
    old=next;if(next)s_.reference(s_.context,1,2,next);
}
bool MappingFileClients::replace(FileIdentity next){
    if(!valid())return false;
    if(clients_[0])if(const auto old=s_.client_file(s_.context,clients_[0]);old&&s_.cache_available(s_.context)){
        s_.reference(s_.context,1,1,old);
        if(s_.is_cached(s_.context,old))s_.usage(s_.context,2,old);
        for(int i=0;i<2;++i)if(clients_[i]){
            s_.release(s_.context,old,clients_[i]);
            s_.reference(s_.context,2,2,clients_[i]);clients_[i]=0;
        }
        // The second membership observation is intentional, including if
        // the usage/release callbacks have changed the cache catalogue.
        if(s_.is_cached(s_.context,old))s_.close(s_.context,old);
        s_.reference(s_.context,2,1,old);
    }
    if(!next){assign(0,0);assign(1,0);return true;}
    if(s_.cache_available(s_.context)&&s_.is_cached(s_.context,next))s_.usage(s_.context,1,next);
    assign(0,s_.acquire(s_.context,next));assign(1,s_.acquire(s_.context,next));return true;
}
bool MappingFileClients::adjust(int first,int last){
    if(!valid())return false;
    if(!clients_[0])return true;
    const auto file=s_.client_file(s_.context,clients_[0]);if(!file)return true;
    const int count=cvtt(s_.rate(s_.context,file));
    if(first==last){s_.diagnostic(s_.context,first,last);return true;}
    s_.prepare(s_.context,clients_[0],first,count,100.0,100.0);
    if(first<last){s_.range(s_.context,clients_[0],first,add(sub(last,first),1),100.0,100.0);return true;}
    s_.range(s_.context,clients_[0],first,add(sub(s_.frames(s_.context,file),first),1),100.0,100.0);
    if(clients_[1]){
        s_.prepare(s_.context,clients_[1],0,count,100.0,100.0);
        s_.range(s_.context,clients_[1],0,add(last,1),100.0,100.0);
    }
    return true;
}
} // namespace elastik_state
