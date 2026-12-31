#pragma once
#include <cstdint>
namespace elastik_state {
struct RenderWorkerLoopServices {
    void* context;
    std::uintptr_t (*make_pool)(void*);
    bool (*stop_requested)(void*);
    void (*process_pending)(void*);
    void (*drain_notifications)(void*);
    void (*drain_pool)(void*,std::uintptr_t);
    void (*sleep)(void*,double seconds);
    std::uintptr_t (*current_thread)(void*);
    void (*remove_worker)(void*,std::uintptr_t);
    void (*release_pool)(void*,std::uintptr_t);
};
// Original 0x7a988, including the complete final iteration after stop is set.
// The literal is the exact double encoded by 0x3fb99999a0000000.
constexpr double original_render_worker_delay=0.100000001490116119384765625;
bool run_original_render_worker(RenderWorkerLoopServices);
// Original 0x40f88: failed host_info returns one; successful CPU count is
// returned unchanged, including zero. The OS observation itself is a binding.
int original_render_worker_count(bool host_info_succeeded,int reported_cpus)noexcept;
} // namespace elastik_state
