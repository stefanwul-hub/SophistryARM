#pragma once
#include "NotificationThreads.h"
#include "OriginalRenderJobController.h"
#include "OriginalRenderWorkerLoop.h"
#include <atomic>
#include <condition_variable>

namespace elastik_state {
// Host-supplied pool services may bind GN autorelease pools later. Empty hooks
// use ordinary C++ scoped ownership, not a reconstruction of GN pool draining.
struct RenderWorkerPools {
    void* context=nullptr;
    std::uintptr_t (*create)(void*)=nullptr;
    void (*drain)(void*,std::uintptr_t)=nullptr;
    void (*release)(void*,std::uintptr_t)=nullptr;
};
// Persistent polling workers, one per caller-supplied host CPU count, matching
// 0x7acfa/0x7a988. Startup waits for registration, never for a rendered job.
// Owner starts/stops/destroys this runtime; mappings and services outlive it.
// The host serializes cache/I/O services separately from the controller lock.
// The execute service renders synchronously on the calling worker and completes
// its job there; it must not spawn another thread or wait for owner delivery.
class RenderWorkers {
public:
    RenderWorkers(NotificationThreads&,RenderJobController&,RenderWorkerPools={});
    ~RenderWorkers();
    RenderWorkers(const RenderWorkers&)=delete;
    RenderWorkers& operator=(const RenderWorkers&)=delete;
    bool start(int workers);
    void request_stop()noexcept{stop_.store(true);}
    bool join();
    int running()const noexcept{return running_.load();}
    int cycles()const noexcept{return cycles_.load();}
    bool failed()const noexcept{return failed_.load();}
    static int default_worker_count()noexcept;
private:
    void run();
    RenderWorkerLoopServices services();
    NotificationThreads& threads_;
    RenderJobController& jobs_;
    RenderWorkerPools pools_;
    std::vector<std::thread> workers_;
    std::atomic<bool> stop_{false},failed_{false};
    std::atomic<int> running_{0},cycles_{0};
    std::mutex startup_mutex_;
    std::condition_variable startup_cv_;
    int started_=0;
    bool start_called_=false;
};
} // namespace elastik_state
