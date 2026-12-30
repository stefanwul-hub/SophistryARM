#include "../src/OriginalNotifications.h"
#include <atomic>
#include <condition_variable>
#include <iostream>
#include <thread>

namespace {
using namespace elastik_state;
constexpr NotificationIdentity observer=NotificationIdentity(0x100000001ull),changed_observer=NotificationIdentity(0x100000002ull),sender=NotificationIdentity(0x200000002ull);
static_assert(sizeof(NotificationIdentity)==8,"This test checks native 64-bit object identities");
struct Fixture {
    std::thread::id owner=std::this_thread::get_id();
    std::atomic<int> warnings{0},wakes{0},deleted{0};
    std::atomic<bool> done{false};
    std::mutex signal_mutex;
    std::condition_variable signal;
    std::shared_ptr<NotificationCenter> center=std::make_shared<NotificationCenter>(services());
    DistributedNotifications hub{hub_services()};
    std::vector<unsigned> delivered;
    unsigned expected=0,changed=0,ready=0;
    bool error=false;
    static bool valid(void*,NotificationIdentity id){return id==observer||id==changed_observer||id==sender;}
    static void warning(void* p,NotificationDiagnostic){++static_cast<Fixture*>(p)->warnings;}
    static void receive(void* p,NotificationIdentity who,const Notification& n){
        auto& f=*static_cast<Fixture*>(p);
        f.error|=std::this_thread::get_id()!=f.owner||n.sender.identity!=sender;
        if(who==observer&&n.name==u"ready"){
            ++f.ready;
            auto payload=std::static_pointer_cast<unsigned>(n.user_info.owner);
            f.error|=!payload||*payload!=n.user_info.identity;
            f.delivered.push_back(unsigned(n.user_info.identity));
            if(n.user_info.identity==f.expected){
                f.center->remove(observer,u"ready",sender);
                f.center->post(u"changed",n.sender,n.user_info);
            }
        }else if(who==changed_observer&&n.name==u"changed"){
            ++f.changed;f.center->remove(changed_observer,u"changed",sender);
        }else f.error=true;
    }
    static std::vector<std::shared_ptr<NotificationCenter>> centers(void* p){return {static_cast<Fixture*>(p)->center};}
    static bool main(void* p){return std::this_thread::get_id()==static_cast<Fixture*>(p)->owner;}
    static void wake(void* p){auto& f=*static_cast<Fixture*>(p);++f.wakes;f.signal.notify_one();}
    NotificationServices services(){return {this,valid,receive,warning};}
    DistributedNotificationServices hub_services(){return {this,centers,main,wake,warning};}
    bool prepare(unsigned n){expected=n;delivered.clear();done=false;return center->observe(observer,u"ready",sender)&&center->observe(changed_observer,u"changed",sender);}
    void produce(unsigned n,std::shared_ptr<void> source){
        for(unsigned i=1;i<=n;++i){
            auto payload=std::shared_ptr<unsigned>(new unsigned(i),[this](unsigned* p){++deleted;delete p;});
            hub.post(u"ready",{sender,source},{i,payload},NotificationMode::WhenIdle,0);
        }
        done.store(true,std::memory_order_release);signal.notify_one();
    }
    bool ordered(unsigned n)const{if(delivered.size()!=n)return false;for(unsigned i=0;i<n;++i)if(delivered[i]!=i+1)return false;return true;}
};
struct Checks {
    std::vector<std::pair<const char*,bool>> values;
    void add(const char* name,bool value){values.emplace_back(name,value);}
    int finish(const Fixture& f){
        std::cout<<"{\"checks\":[";int passed=0;
        for(std::size_t i=0;i<values.size();++i){if(i)std::cout<<',';std::cout<<"{\"case\":\""<<values[i].first<<"\",\"passed\":"<<(values[i].second?"true":"false")<<'}';passed+=values[i].second;}
        std::cout<<"],\"passed\":"<<passed<<",\"total\":"<<values.size()<<",\"ready_deliveries\":"<<f.ready<<",\"changed_deliveries\":"<<f.changed<<",\"worker_wakes\":"<<f.wakes.load()<<",\"payload_releases\":"<<f.deleted.load()<<"}\n";
        return passed==int(values.size())?0:2;
    }
};
}
int main(){
    Checks checks;Fixture f;checks.add("native identities exceed 32 bits",observer>0xffffffffu&&sender>0xffffffffu);
    checks.add("register owner-thread observers",f.prepare(256));
    auto source=std::make_shared<int>(17);std::weak_ptr<void> weak=source;
    std::thread worker([&f,source]{f.produce(256,source);});source.reset();worker.join();
    checks.add("worker cannot directly deliver queued notifications",f.delivered.empty()&&f.center->queued_notifications().size()==256);
    checks.add("queued sender and payload ownership retained",!weak.expired()&&f.deleted.load()==0);
    checks.add("owner drain delivers in FIFO order",f.center->fire_queued()&&f.ordered(256));
    checks.add("callback can unsubscribe and enqueue changed notification",f.changed==1&&f.center->observer_records().empty()&&!f.center->has_queued());
    checks.add("drained ownership released",weak.expired()&&f.deleted.load()==256);
    checks.add("prepare concurrent producer and owner drain",f.prepare(2048));
    std::thread concurrent([&f]{f.produce(2048,{});});
    while(!f.done.load(std::memory_order_acquire)||f.center->has_queued()){
        f.center->fire_queued();
        if(!f.done.load(std::memory_order_acquire)&&!f.center->has_queued()){
            std::unique_lock<std::mutex> lock(f.signal_mutex);f.signal.wait_for(lock,std::chrono::milliseconds(10));
        }
    }
    concurrent.join();f.center->fire_queued();
    checks.add("concurrent posting preserves FIFO and loses no deliveries",f.ordered(2048));
    checks.add("all callbacks execute on the owner thread",!f.error&&f.warnings.load()==0);
    checks.add("one worker wake per distributed post",f.wakes.load()==2304);
    checks.add("concurrent drain releases every payload",f.deleted.load()==2304&&f.changed==2&&!f.center->has_queued()&&f.center->observer_records().empty());
    // Coalescing releases the discarded payload, retaining the replacement.
    f.center->observe(observer,u"discard",sender);
    auto old=std::make_shared<int>(1),next=std::make_shared<int>(2);std::weak_ptr<void> old_weak=old,next_weak=next;
    f.center->post(u"discard",{sender,{}},{1,old});old.reset();
    f.center->post(u"discard",{sender,{}},{2,next});next.reset();
    checks.add("coalescing releases replaced payload ownership",old_weak.expired()&&!next_weak.expired()&&f.center->queued_notifications().size()==1);
    f.center->remove(observer);f.center->fire_queued();
    checks.add("unobserved queued payload is still released",next_weak.expired()&&!f.center->has_queued());
    return checks.finish(f);
}
