#include "NotificationThreads.h"
#include <map>
#include <utility>

namespace elastik_state {
struct NotificationThreadEntry {
    OriginalThreadState thread;
    std::thread::id owner=std::this_thread::get_id();
    std::shared_ptr<NotificationCenter> center;
    int leases=0;
    bool managed=false;
};
namespace {
thread_local std::map<const NotificationThreadState*,std::weak_ptr<NotificationThreadEntry>> native_tls;
}
struct NotificationThreadState {
    std::recursive_mutex mutex;
    NotificationServices notifications;
    void* wake_context;
    void(*wake)(void*);
    ThreadToken next_token=ThreadToken(0x100000000ull);
    std::map<OriginalThreadState*,std::shared_ptr<NotificationThreadEntry>> entries;
    OriginalThreadRegistry registry;
    NotificationThreadState(NotificationServices n,void* p,void(*w)(void*)):notifications(n),wake_context(p),wake(w),registry(services()){registry.tls_enabled=true;}
    std::shared_ptr<NotificationThreadEntry> current()const{
        const auto it=native_tls.find(this);return it==native_tls.end()?std::shared_ptr<NotificationThreadEntry>{}:it->second.lock();
    }
    ThreadRegistryServices services(){return {this,
        [](void* p,ThreadToken token){auto& s=*static_cast<NotificationThreadState*>(p);auto e=std::make_shared<NotificationThreadEntry>();
            e->thread.token=token;e->thread.identity=reinterpret_cast<std::uintptr_t>(e.get());e->thread.pools=1;
            auto* result=&e->thread;s.entries.emplace(result,std::move(e));return result;},
        [](void* p){auto e=static_cast<NotificationThreadState*>(p)->current();return e?&e->thread:nullptr;},
        [](void* p,OriginalThreadState* t){auto& s=*static_cast<NotificationThreadState*>(p);native_tls[&s]=s.entries.at(t);},
        [](void* p){auto& s=*static_cast<NotificationThreadState*>(p);auto e=s.current();if(!e)return std::uintptr_t(0);
            e->center=std::make_shared<NotificationCenter>(s.notifications);return reinterpret_cast<std::uintptr_t>(e->center.get());},
        [](void*,int,std::uintptr_t){}, // shared_ptr scopes own native centers; GN pools are not emulated.
        [](void*){},[](void*,OriginalThreadState&){}
    };}
    std::vector<std::shared_ptr<NotificationCenter>> snapshot(){
        std::lock_guard<std::recursive_mutex> guard(mutex);std::vector<std::shared_ptr<NotificationCenter>> result;
        const int count=registry.count();result.reserve(count);
        for(int i=0;i<count;++i){auto* t=registry.at(i);result.push_back(entries.at(t)->center);}return result;
    }
};
NotificationThreadAttachment::NotificationThreadAttachment(std::shared_ptr<NotificationThreadState> s,std::shared_ptr<NotificationThreadEntry> e):state_(std::move(s)),entry_(std::move(e)){}
NotificationThreadAttachment::~NotificationThreadAttachment(){if(!reset())std::terminate();}
NotificationThreadAttachment::NotificationThreadAttachment(NotificationThreadAttachment&& other)noexcept:state_(std::move(other.state_)),entry_(std::move(other.entry_)){}
NotificationThreadAttachment& NotificationThreadAttachment::operator=(NotificationThreadAttachment&& other)noexcept{
    if(this!=&other){if(!reset())std::terminate();state_=std::move(other.state_);entry_=std::move(other.entry_);}return *this;
}
ThreadToken NotificationThreadAttachment::token()const noexcept{return entry_?entry_->thread.token:0;}
bool NotificationThreadAttachment::reset(){
    if(!entry_)return true;
    if(entry_->owner!=std::this_thread::get_id())return false;
    auto state=state_;auto retired=entry_;
    {
        std::lock_guard<std::recursive_mutex> guard(state->mutex);
        if(--entry_->leases==0){
            if(entry_->managed)state->registry.managed_leave(entry_->thread);
            state->registry.cleanup(entry_->thread);state->entries.erase(&entry_->thread);native_tls.erase(state.get());
        }
    }
    entry_.reset();state_.reset(); // Last center/payload owners release outside the registry lock.
    return true;
}
NotificationThreads::NotificationThreads(NotificationServices services,void* p,void(*wake)(void*))
    :state_(std::make_shared<NotificationThreadState>(services,p,wake)){}
NotificationThreadAttachment NotificationThreads::attach_current(bool main,bool managed){
    auto& s=*state_;std::lock_guard<std::recursive_mutex> guard(s.mutex);
    if(auto e=s.current()){++e->leases;if(main)e->thread.main=1;return {state_,std::move(e)};}
    if(s.registry.count()>=OriginalThreadRegistry::capacity)return {};
    const auto token=++s.next_token;OriginalThreadState* t=nullptr;
    if(!managed)t=s.registry.current(token);
    if(managed){
        // Native startup uses the same constructor service, then the original
        // managed entry ordering rather than the lazy current-thread path.
        const auto service=s.services();t=service.construct(&s,token);
        if(!s.registry.managed_enter(*t)){s.entries.erase(t);native_tls.erase(&s);return {};}
    }
    if(!t)return {};
    auto e=s.entries.at(t);e->managed=managed;e->leases=1;t->main=main?1:0;return {state_,std::move(e)};
}
std::shared_ptr<NotificationCenter> NotificationThreads::current_center(){
    auto& s=*state_;std::lock_guard<std::recursive_mutex> guard(s.mutex);auto e=s.current();if(!e)return {};
    s.registry.center(e->thread);return e->center;
}
bool NotificationThreads::drain_current(){auto center=current_center();return center&&center->fire_queued();}
bool NotificationThreads::current_is_main()const{
    auto& s=*state_;std::lock_guard<std::recursive_mutex> guard(s.mutex);auto e=s.current();return e&&e->thread.main!=0;
}
ThreadToken NotificationThreads::current_token()const{
    auto& s=*state_;std::lock_guard<std::recursive_mutex> guard(s.mutex);auto e=s.current();return e?e->thread.token:0;
}
int NotificationThreads::attached_count()const{auto& s=*state_;std::lock_guard<std::recursive_mutex> guard(s.mutex);return s.registry.count();}
std::vector<std::shared_ptr<NotificationCenter>> NotificationThreads::centers()const{return state_->snapshot();}
DistributedNotificationServices NotificationThreads::distributed_services(){return {state_.get(),
    [](void* p){return static_cast<NotificationThreadState*>(p)->snapshot();},
    [](void* p){auto& s=*static_cast<NotificationThreadState*>(p);std::lock_guard<std::recursive_mutex> guard(s.mutex);auto e=s.current();return e&&e->thread.main!=0;},
    [](void* p){auto& s=*static_cast<NotificationThreadState*>(p);if(s.wake)s.wake(s.wake_context);},
    [](void* p,NotificationDiagnostic d){auto& s=*static_cast<NotificationThreadState*>(p);if(s.notifications.diagnostic)s.notifications.diagnostic(s.notifications.context,d);},
    [](void* p){static_cast<NotificationThreadState*>(p)->mutex.lock();},
    [](void* p){static_cast<NotificationThreadState*>(p)->mutex.unlock();}
};}
} // namespace elastik_state
