#include "OriginalThreadRegistry.h"

namespace elastik_state {
bool OriginalThreadRegistry::valid()const noexcept{
    return s_.construct&&s_.get_specific&&s_.set_specific&&s_.construct_center&&s_.release&&s_.startup_ready&&s_.invoke;
}
OriginalThreadSlot* OriginalThreadRegistry::find(ThreadToken token)noexcept{
    for(auto& slot:slots_)if(slot.active&&slot.token==token)return &slot;
    return nullptr;
}
OriginalThreadState* OriginalThreadRegistry::bind(ThreadToken token){
    if(!valid())return nullptr;
    if(auto* slot=find(token))return slot->thread;
    for(auto& slot:slots_)if(!slot.active){
        auto* thread=s_.construct(s_.context,token);if(!thread)return nullptr;
        thread->token=token;slot={token,thread,true};return thread;
    }
    return nullptr;
}
OriginalThreadState* OriginalThreadRegistry::current(ThreadToken token){
    if(!valid())return nullptr;
    if(tls_enabled)if(auto* thread=s_.get_specific(s_.context))return thread;
    auto* thread=bind(token);
    // The original dereferences a null record after a full-table failure.
    // Reject that native invalid-memory domain before storing a TLS value.
    if(thread&&tls_enabled)s_.set_specific(s_.context,thread);
    return thread;
}
void OriginalThreadRegistry::remove(OriginalThreadState& thread)noexcept{
    for(auto& slot:slots_)if(slot.active&&slot.thread==&thread){slot={};break;}
}
int OriginalThreadRegistry::count()const noexcept{int n=0;for(auto& slot:slots_)n+=slot.active;return n;}
OriginalThreadState* OriginalThreadRegistry::at(int ordinal)const noexcept{
    if(ordinal<0)return nullptr;
    for(auto& slot:slots_)if(slot.active){if(!ordinal)return slot.thread;--ordinal;}
    return nullptr;
}
std::uintptr_t OriginalThreadRegistry::center(OriginalThreadState& thread){
    if(!valid())return 0;
    if(!thread.center)thread.center=s_.construct_center(s_.context);
    return thread.center;
}
bool OriginalThreadRegistry::managed_enter(OriginalThreadState& thread){
    if(!valid())return false;
    thread.running=1;if(tls_enabled)s_.set_specific(s_.context,&thread);
    bool registered=false;
    for(auto& slot:slots_)if(!slot.active){slot={thread.token,&thread,true};registered=true;break;}
    if(tls_enabled)s_.startup_ready(s_.context);
    return registered;
}
bool OriginalThreadRegistry::run_managed(OriginalThreadState& thread){
    if(!valid())return false;
    // A full table does not stop the original callback. The return value
    // reports registration, while running/TLS/callback ordering is retained.
    const bool registered=managed_enter(thread);s_.invoke(s_.context,thread);managed_leave(thread);return registered;
}
void OriginalThreadRegistry::cleanup(OriginalThreadState& thread){
    if(!valid())return;
    remove(thread);
    if(thread.center)s_.release(s_.context,1,thread.center);
    thread.center=0;
    if(thread.pools)s_.release(s_.context,2,thread.pools);
    thread.pools=0;
    // The original does not clear TLS here. Native registration guards clear
    // their platform TLS when leaving the thread's attachment scope.
}
} // namespace elastik_state
