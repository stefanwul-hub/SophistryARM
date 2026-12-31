#pragma once
#include <array>
#include <cstdint>

namespace elastik_state {
using ThreadToken=std::uintptr_t;
struct OriginalThreadState {
    ThreadToken token=0;
    std::uintptr_t identity=0,center=0,pools=0,function=0,data=0;
    std::int8_t main=0,running=0;
};
struct OriginalThreadSlot {ThreadToken token=0;OriginalThreadState* thread=nullptr;bool active=false;};
struct ThreadRegistryServices {
    void* context;
    OriginalThreadState* (*construct)(void*,ThreadToken);
    OriginalThreadState* (*get_specific)(void*);
    void (*set_specific)(void*,OriginalThreadState*);
    std::uintptr_t (*construct_center)(void*);
    void (*release)(void*,int kind,std::uintptr_t); // 1 center, 2 pool list
    void (*startup_ready)(void*);
    void (*invoke)(void*,OriginalThreadState&);
};

// Original fixed 1024-record thread map. Allocation/init, locks, TLS storage,
// GN ownership, startup semaphore and callback invocation are services. Calls
// are serialized externally. Object storage outlives every active map record.
class OriginalThreadRegistry {
public:
    static constexpr int capacity=1024;
    explicit OriginalThreadRegistry(ThreadRegistryServices s):s_(s){}
    bool tls_enabled=false;
    OriginalThreadSlot* find(ThreadToken) noexcept;                 // 0x405bc
    OriginalThreadState* bind(ThreadToken);                        // 0x4084c
    OriginalThreadState* current(ThreadToken);                     // 0x410a8
    void remove(OriginalThreadState&) noexcept;                    // 0x40636
    int count()const noexcept;                                    // 0x40b74
    OriginalThreadState* at(int ordinal)const noexcept;             // 0x40b9c
    std::uintptr_t center(OriginalThreadState&);                   // 0x40bfe
    bool managed_enter(OriginalThreadState&);                      // 0x40fd2 prefix
    void managed_leave(OriginalThreadState& t)noexcept{t.running=0;}
    bool run_managed(OriginalThreadState&);                        // 0x40fd2
    void cleanup(OriginalThreadState&);                            // 0x41314
    const std::array<OriginalThreadSlot,capacity>& slots()const noexcept{return slots_;}
private:
    bool valid()const noexcept;
    ThreadRegistryServices s_;
    std::array<OriginalThreadSlot,capacity> slots_{};
};
} // namespace elastik_state
