#include "OriginalRenderWorkerLoop.h"
namespace elastik_state {
int original_render_worker_count(bool ok,int count)noexcept{return ok?count:1;}
bool run_original_render_worker(RenderWorkerLoopServices s){
    if(!s.make_pool||!s.stop_requested||!s.process_pending||!s.drain_notifications||!s.drain_pool||!s.sleep||!s.current_thread||!s.remove_worker||!s.release_pool)return false;
    const auto pool=s.make_pool(s.context);
    while(!s.stop_requested(s.context)){
        s.process_pending(s.context);s.drain_notifications(s.context);s.drain_pool(s.context,pool);
        s.sleep(s.context,original_render_worker_delay);
    }
    s.remove_worker(s.context,s.current_thread(s.context));if(pool)s.release_pool(s.context,pool);return true;
}
} // namespace elastik_state
