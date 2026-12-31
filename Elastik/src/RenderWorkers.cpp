#include "RenderWorkers.h"
#include <chrono>
#include <system_error>

namespace elastik_state {
RenderWorkers::RenderWorkers(NotificationThreads& threads,RenderJobController& jobs,RenderWorkerPools pools)
    :threads_(threads),jobs_(jobs),pools_(pools){}
RenderWorkers::~RenderWorkers(){request_stop();if(!join())std::terminate();}
int RenderWorkers::default_worker_count()noexcept{
    const unsigned n=std::thread::hardware_concurrency();return original_render_worker_count(n!=0,int(n));
}
bool RenderWorkers::start(int count){
    if(start_called_||count<0||count>OriginalThreadRegistry::capacity-threads_.attached_count()||
       bool(pools_.create)!=bool(pools_.drain)||bool(pools_.create)!=bool(pools_.release))return false;
    start_called_=true;workers_.reserve(count);
    try {for(int i=0;i<count;++i)workers_.emplace_back([this]{run();});}
    catch(const std::system_error&){failed_=true;request_stop();join();return false;}
    std::unique_lock<std::mutex> guard(startup_mutex_);startup_cv_.wait(guard,[this,count]{return started_==count;});
    return !failed_;
}
bool RenderWorkers::join(){
    for(auto& thread:workers_)if(thread.joinable()&&thread.get_id()==std::this_thread::get_id())return false;
    for(auto& thread:workers_)if(thread.joinable())thread.join();
    return true;
}
RenderWorkerLoopServices RenderWorkers::services(){return {this,
    [](void* p){auto& s=*static_cast<RenderWorkers*>(p);return s.pools_.create?s.pools_.create(s.pools_.context):std::uintptr_t(1);},
    [](void* p){return static_cast<RenderWorkers*>(p)->stop_.load();},
    [](void* p){auto& s=*static_cast<RenderWorkers*>(p);++s.cycles_;
        const auto after=[](void* context,const RenderJobPtr&){auto& worker=*static_cast<RenderWorkers*>(context);
            // 0x7a826 drains the current thread center after EACH rendered job,
            // in addition to the outer 0x7a988 drain after the pending batch.
            if(!worker.threads_.drain_current()){worker.failed_=true;worker.request_stop();}};
        if(!s.jobs_.start_pending(&s,after)){s.failed_=true;s.request_stop();}},
    [](void* p){auto& s=*static_cast<RenderWorkers*>(p);if(!s.threads_.drain_current()){s.failed_=true;s.request_stop();}},
    [](void* p,std::uintptr_t pool){auto& s=*static_cast<RenderWorkers*>(p);if(s.pools_.drain)s.pools_.drain(s.pools_.context,pool);},
    [](void*,double seconds){std::this_thread::sleep_for(std::chrono::milliseconds(int(seconds*1000.0)));},
    [](void* p){return static_cast<RenderWorkers*>(p)->threads_.current_token();},
    [](void*,std::uintptr_t){}, // The joined native handles own the worker list.
    [](void* p,std::uintptr_t pool){auto& s=*static_cast<RenderWorkers*>(p);if(s.pools_.release)s.pools_.release(s.pools_.context,pool);}
};}
void RenderWorkers::run(){
    auto attached=threads_.attach_current(false,true);
    if(!attached){failed_=true;request_stop();}
    else ++running_;
    {
        std::lock_guard<std::mutex> guard(startup_mutex_);++started_;startup_cv_.notify_all();
    }
    if(attached){
        if(!run_original_render_worker(services()))failed_=true;
        attached.reset();--running_;
    }
}
} // namespace elastik_state
