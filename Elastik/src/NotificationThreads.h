#pragma once
#include "OriginalNotifications.h"
#include "OriginalThreadRegistry.h"
#include <thread>

namespace elastik_state {
struct NotificationThreadState;
struct NotificationThreadEntry;
class NotificationThreadAttachment {
public:
    NotificationThreadAttachment()=default;
    ~NotificationThreadAttachment();
    NotificationThreadAttachment(NotificationThreadAttachment&&)noexcept;
    NotificationThreadAttachment& operator=(NotificationThreadAttachment&&)noexcept;
    NotificationThreadAttachment(const NotificationThreadAttachment&)=delete;
    NotificationThreadAttachment& operator=(const NotificationThreadAttachment&)=delete;
    explicit operator bool()const noexcept{return bool(entry_);}
    bool reset(); // Must be called on the attached thread, including destruction.
    ThreadToken token()const noexcept;
private:
    friend class NotificationThreads;
    NotificationThreadAttachment(std::shared_ptr<NotificationThreadState>,std::shared_ptr<NotificationThreadEntry>);
    std::shared_ptr<NotificationThreadState> state_;
    std::shared_ptr<NotificationThreadEntry> entry_;
};

// Native lifetime/TLS/lock binding for the original sparse thread map. Explicit
// attachment scopes replace GN thread object/autorelease ownership. Each
// attached thread lazily owns one center. The host services outlive all scopes.
class NotificationThreads {
public:
    NotificationThreads(NotificationServices,void* wake_context,void(*wake_main_loop)(void*));
    NotificationThreadAttachment attach_current(bool main=false,bool managed=false);
    std::shared_ptr<NotificationCenter> current_center();
    bool drain_current(); // Callbacks run outside the registry lock.
    bool current_is_main()const;
    ThreadToken current_token()const;
    int attached_count()const;
    std::vector<std::shared_ptr<NotificationCenter>> centers()const;
    DistributedNotificationServices distributed_services();
private:
    std::shared_ptr<NotificationThreadState> state_;
};
} // namespace elastik_state
