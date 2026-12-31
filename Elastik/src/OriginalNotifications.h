#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace elastik_state {

using NotificationIdentity = std::uintptr_t;
struct NotificationObject {
    NotificationIdentity identity = 0;
    // Native callers can keep the original sender/user-info ownership alive.
    // With no owner, the caller maintains lifetime until delivery or rejection.
    std::shared_ptr<void> owner;
};
struct Notification {
    std::u16string name;
    NotificationObject sender, user_info;
};
struct NotificationObserver {
    NotificationIdentity observer;
    std::u16string name;
    NotificationIdentity sender;
};
enum class NotificationMode : int { WhenIdle = 1, ASAP = 2, Now = 3 };
enum class NotificationDiagnostic : int {
    MissingName = 1, MissingSender, ObsoleteASAP, DamagedSender, DistributedNowUnsupported
};
struct NotificationServices {
    void* context;
    bool (*object_valid)(void*, NotificationIdentity);
    void (*deliver)(void*, NotificationIdentity observer, const Notification&);
    void (*diagnostic)(void*, NotificationDiagnostic);
};

// Original GNNotificationCenter control policy. Observe/remove/dispatch/drain
// belong to one owner thread; a worker may post WhenIdle concurrently. The
// queue and records are protected, and callbacks run with no internal lock.
// Observer identities are not retained, matching the original registration.
// The host supplies validity and receiver dispatch; callbacks do not throw.
// Validity is a nonmutating predicate. Receiver callbacks may change observer
// registrations and post/drain notifications reentrantly on the owner thread.
class NotificationCenter {
public:
    explicit NotificationCenter(NotificationServices services) : services_(services) {}
    NotificationCenter(const NotificationCenter&) = delete;
    NotificationCenter& operator=(const NotificationCenter&) = delete;
    bool observe(NotificationIdentity, std::optional<std::u16string> name, NotificationIdentity sender = 0);
    bool remove(NotificationIdentity, std::optional<std::u16string> name = std::nullopt, NotificationIdentity sender = 0);
    bool post(std::optional<std::u16string> name, NotificationObject sender, NotificationObject user_info = {},
              NotificationMode mode = NotificationMode::WhenIdle, std::uint32_t coalesce = 3);
    bool fire_queued();
    std::vector<NotificationIdentity> observers_for(std::optional<std::u16string> name) const;
    std::vector<NotificationObserver> observer_records() const;
    std::vector<Notification> queued_notifications() const;
    bool has_queued() const;

private:
    bool valid() const noexcept;
    void dispatch(const Notification&);
    NotificationServices services_;
    mutable std::mutex mutex_;
    std::vector<NotificationObserver> observers_;
    std::deque<Notification> queue_;
};

struct DistributedNotificationServices {
    void* context;
    // Snapshot order is the original thread-registry order, including null
    // centers. Registry ownership and main-loop scheduling are host services.
    std::vector<std::shared_ptr<NotificationCenter>> (*centers)(void*);
    bool (*is_main_thread)(void*);
    void (*wake_main_loop)(void*);
    void (*diagnostic)(void*, NotificationDiagnostic);
    void (*lock_registry)(void*)=nullptr;
    void (*unlock_registry)(void*)=nullptr;
};
class DistributedNotifications {
public:
    explicit DistributedNotifications(DistributedNotificationServices services) : services_(services) {}
    bool post(std::optional<std::u16string> name, NotificationObject sender, NotificationObject user_info = {},
              NotificationMode mode = NotificationMode::WhenIdle, std::uint32_t coalesce = 3);
private:
    DistributedNotificationServices services_;
};

} // namespace elastik_state
