#include "../src/OriginalNotifications.h"
#include <array>
#include <cstdio>
#include <map>

namespace {
using namespace elastik_state;
using Command=std::array<int,9>;
struct Event { int type,center,observer,sender,info,code;std::u16string name; };
struct Fixture {
    struct Link { Fixture* fixture=nullptr;int center=0; };
    std::vector<std::u16string> names;
    std::array<int,9> alive{};
    bool main=true;
    std::array<bool,3> attached{{true,true,true}};
    std::array<std::vector<Command>,9> actions;
    std::array<Link,3> links;
    std::array<std::shared_ptr<NotificationCenter>,3> centers;
    std::vector<Event> events;
    DistributedNotifications distributed;
    explicit Fixture(std::vector<std::u16string> input) : names(std::move(input)),distributed(hub_services()) {
        alive.fill(1);alive[0]=0;
        for(int i=0;i<3;++i){links[i]={this,i};centers[i]=std::make_shared<NotificationCenter>(NotificationServices{&links[i],valid,deliver,warning});}
    }
    std::optional<std::u16string> name(int id)const{return id<0?std::nullopt:std::optional<std::u16string>(names[std::size_t(id)]);}
    static bool valid(void* p,NotificationIdentity id){auto& f=*static_cast<Link*>(p)->fixture;return id>0&&id<f.alive.size()&&f.alive[id];}
    static void warning(void* p,NotificationDiagnostic code){auto& link=*static_cast<Link*>(p);link.fixture->events.push_back({2,-1,0,0,0,int(code),{}});}
    static void deliver(void* p,NotificationIdentity who,const Notification& n){
        auto& link=*static_cast<Link*>(p);auto& f=*link.fixture;
        f.events.push_back({1,link.center,int(who),int(n.sender.identity),int(n.user_info.identity),0,n.name});
        auto steps=std::move(f.actions[who]);f.actions[who].clear();
        for(const auto& step:steps)f.apply(step);
    }
    static std::vector<std::shared_ptr<NotificationCenter>> snapshot(void* p){
        auto& f=*static_cast<Fixture*>(p);std::vector<std::shared_ptr<NotificationCenter>> out;
        for(int i=0;i<3;++i)out.push_back(f.attached[i]?f.centers[i]:nullptr);
        return out;
    }
    static bool is_main(void* p){return static_cast<Fixture*>(p)->main;}
    static void wake(void* p){static_cast<Fixture*>(p)->events.push_back({3,-1,0,0,0,0,{}});}
    static void hub_warning(void* p,NotificationDiagnostic code){static_cast<Fixture*>(p)->events.push_back({2,-1,0,0,0,int(code),{}});}
    DistributedNotificationServices hub_services(){return {this,snapshot,is_main,wake,hub_warning};}
    std::vector<NotificationIdentity> apply(const Command& c){
        const int op=c[0],at=c[1],who=c[2];auto& center=*centers[at];
        if(op==0)center.observe(NotificationIdentity(who),name(c[3]),NotificationIdentity(c[4]));
        else if(op==1)center.remove(NotificationIdentity(who),name(c[3]),NotificationIdentity(c[4]));
        else if(op==2)center.post(name(c[3]),{NotificationIdentity(c[4]),{}},{NotificationIdentity(c[5]),{}},NotificationMode(c[6]),std::uint32_t(c[7]));
        else if(op==3)center.fire_queued();
        else if(op==4)distributed.post(name(c[3]),{NotificationIdentity(c[4]),{}},{NotificationIdentity(c[5]),{}},NotificationMode(c[6]),std::uint32_t(c[7]));
        else if(op==5)alive[who]=int(bool(c[8]));
        else if(op==6)main=bool(c[8]);
        else if(op==7)attached[at]=bool(c[8]);
        else if(op==8)return center.observers_for(name(c[3]));
        return {};
    }
};
template<class T>bool write(T v){return std::fwrite(&v,sizeof(v),1,stdout)==1;}
template<class T>bool read(T& v){return std::fread(&v,sizeof(v),1,stdin)==1;}
bool text(std::u16string_view s){return write(int(s.size()))&&(s.empty()||std::fwrite(s.data(),2,s.size(),stdout)==s.size());}
bool read_text(std::u16string& s){int n;if(!read(n)||n<0||n>65536)return false;s.resize(n);return !n||std::fread(s.data(),2,n,stdin)==std::size_t(n);}
bool snapshot(Fixture& f){
    for(int id=1;id<=8;++id)if(!write(f.alive[id]))return false;
    if(!write(int(f.main)))return false;
    for(bool v:f.attached)if(!write(int(v)))return false;
    for(int id=1;id<=8;++id)if(!write(int(!f.actions[id].empty())))return false;
    for(const auto& center:f.centers){
        auto records=center->observer_records();if(!write(int(records.size())))return false;
        for(const auto& r:records)if(!write(int(r.observer))||!text(r.name)||!write(int(r.sender)))return false;
        auto queue=center->queued_notifications();if(!write(int(queue.size())))return false;
        for(const auto& n:queue)if(!text(n.name)||!write(int(n.sender.identity))||!write(int(n.user_info.identity)))return false;
        if(!write(int(center->has_queued())))return false;
    }
    if(!write(int(f.events.size())))return false;
    for(const auto& e:f.events)if(!write(e.type)||!write(e.center)||!write(e.observer)||!write(e.sender)||!write(e.info)||!write(e.code)||!text(e.name))return false;
    return true;
}
bool validation(){
    NotificationCenter bad({});int passed=0;
    passed+=!bad.observe(1,u"n");passed+=!bad.remove(1);passed+=!bad.post(u"n",{1,{}});passed+=!bad.fire_queued();
    Fixture f({u"n"});auto& center=*f.centers[0];
    passed+=!center.observe(0,u"n");passed+=!center.observe(1,std::nullopt);passed+=!center.remove(0);
    passed+=!center.post(std::nullopt,{1,{}});passed+=!center.post(u"n",{});
    DistributedNotifications missing({});passed+=!missing.post(u"n",{1,{}});
    return write(passed)&&write(int(center.observer_records().empty()&&!center.has_queued()));
}
bool read_command(Command& c,int names){
    if(std::fread(c.data(),4,c.size(),stdin)!=c.size())return false;
    return c[0]>=0&&c[0]<=8&&c[1]>=0&&c[1]<3&&c[2]>=1&&c[2]<=8&&c[3]>=-1&&c[3]<names&&c[4]>=0&&c[4]<=8&&c[5]>=0&&c[5]<=8;
}
bool run(int count){
    if(count==0)return validation();
    if(count<0||count>1024)return false;
    int n;if(!read(n)||n<1||n>128)return false;std::vector<std::u16string> names(n);
    for(auto& s:names)if(!read_text(s))return false;
    Fixture f(std::move(names));int flag;
    if(!read(flag))return false;
    f.main=bool(flag);
    for(auto& a:f.attached){if(!read(flag))return false;a=bool(flag);}
    int armed;if(!read(armed)||armed<0||armed>8)return false;
    for(int i=0;i<armed;++i){int who,steps;if(!read(who)||!read(steps)||who<1||who>8||steps<0||steps>16)return false;
        f.actions[who].resize(steps);for(auto& c:f.actions[who])if(!read_command(c,n))return false;}
    if(!write(-1)||!snapshot(f))return false;
    for(int i=0;i<count;++i){Command c;if(!read_command(c,n))return false;auto ids=f.apply(c);
        if(c[0]==8){if(!write(int(ids.size())))return false;for(auto id:ids)if(!write(int(id)))return false;}
        else if(!write(-1))return false;
        if(!snapshot(f))return false;
    }
    return true;
}
}
int main(){int count;if(!read(count))return 2;return run(count)&&std::fflush(stdout)==0?0:2;}
