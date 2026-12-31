#include "OriginalNotifications.h"

namespace elastik_state {

bool NotificationCenter::valid() const noexcept {
    return services_.object_valid && services_.deliver && services_.diagnostic;
}
bool NotificationCenter::observe(NotificationIdentity observer, std::optional<std::u16string> name,
                                 NotificationIdentity sender) {
    if (!valid() || !observer || !name) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    observers_.push_back({observer, std::move(*name), sender}); // Duplicates are retained.
    return true;
}
bool NotificationCenter::remove(NotificationIdentity observer, std::optional<std::u16string> name,
                                NotificationIdentity sender) {
    if (!valid() || !observer) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    for (std::size_t i = observers_.size(); i > 0; --i) {
        const auto& item = observers_[i-1];
        // A null name removes every registration of this observer, even when
        // the caller supplied a nonzero sender filter.
        if (item.observer == observer && (!name || (item.name == *name && (!sender || item.sender == sender))))
            observers_.erase(observers_.begin() + std::ptrdiff_t(i-1));
    }
    return true;
}
bool NotificationCenter::post(std::optional<std::u16string> name, NotificationObject sender,
                              NotificationObject user_info, NotificationMode mode, std::uint32_t mask) {
    if (!valid()) return false;
    if (!name) { services_.diagnostic(services_.context, NotificationDiagnostic::MissingName); return false; }
    if (!sender.identity) { services_.diagnostic(services_.context, NotificationDiagnostic::MissingSender); return false; }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (observers_.empty()) return true;
    }
    Notification notification{std::move(*name), std::move(sender), std::move(user_info)};
    if (mode == NotificationMode::Now) dispatch(notification);
    else if (mode == NotificationMode::ASAP) services_.diagnostic(services_.context, NotificationDiagnostic::ObsoleteASAP);
    else if (mode == NotificationMode::WhenIdle) {
        std::vector<Notification> discarded;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (std::size_t i = queue_.size(); i > 0; --i) {
                const auto& old = queue_[i-1];
                if ((mask & 1u) && old.name == notification.name &&
                    (!(mask & 2u) || old.sender.identity == notification.sender.identity)) {
                    discarded.push_back(std::move(queue_[i-1]));
                    queue_.erase(queue_.begin() + std::ptrdiff_t(i-1));
                }
            }
            queue_.push_back(std::move(notification));
        }
        // User-owned sender/payload objects are released outside the lock.
    }
    return true;
}
void NotificationCenter::dispatch(const Notification& notification) {
    std::ptrdiff_t index;
    {
        std::lock_guard<std::mutex> lock(mutex_); index = std::ptrdiff_t(observers_.size());
    }
    while (--index >= 0) {
        NotificationObserver item;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (index >= std::ptrdiff_t(observers_.size())) { index = std::ptrdiff_t(observers_.size()); continue; }
            item = observers_[std::size_t(index)];
        }
        if (!services_.object_valid(services_.context, notification.sender.identity)) {
            services_.diagnostic(services_.context, NotificationDiagnostic::DamagedSender); return;
        }
        if (!services_.object_valid(services_.context, item.observer)) remove(item.observer);
        else if (item.name == notification.name && (!item.sender || item.sender == notification.sender.identity))
            services_.deliver(services_.context, item.observer, notification);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            // Deliberately retain the original live reverse traversal, rather
            // than snapshotting. Removing earlier records can repeat a call.
            if (std::ptrdiff_t(observers_.size()) < index) index = std::ptrdiff_t(observers_.size());
        }
    }
}
bool NotificationCenter::fire_queued() {
    if (!valid()) return false;
    for (;;) {
        Notification notification;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (queue_.empty()) return true;
            notification = std::move(queue_.front()); queue_.pop_front();
        }
        dispatch(notification); // Newly queued work is consumed by this drain.
    }
}
std::vector<NotificationIdentity> NotificationCenter::observers_for(std::optional<std::u16string> name) const {
    std::vector<NotificationIdentity> result;
    if (!valid()) return result;
    const auto records = observer_records();
    for (auto i = records.rbegin(); i != records.rend(); ++i)
        if (services_.object_valid(services_.context, i->observer) && name && i->name == *name) result.push_back(i->observer);
    return result;
}
std::vector<NotificationObserver> NotificationCenter::observer_records() const {
    std::lock_guard<std::mutex> lock(mutex_); return observers_;
}
std::vector<Notification> NotificationCenter::queued_notifications() const {
    std::lock_guard<std::mutex> lock(mutex_); return {queue_.begin(), queue_.end()};
}
bool NotificationCenter::has_queued() const { std::lock_guard<std::mutex> lock(mutex_); return !queue_.empty(); }

bool DistributedNotifications::post(std::optional<std::u16string> name, NotificationObject sender,
                                     NotificationObject user_info, NotificationMode mode, std::uint32_t mask) {
    if (!services_.centers || !services_.is_main_thread || !services_.wake_main_loop || !services_.diagnostic ||
        bool(services_.lock_registry)!=bool(services_.unlock_registry)) return false;
    if (mode == NotificationMode::Now) {
        services_.diagnostic(services_.context, NotificationDiagnostic::DistributedNowUnsupported); return true;
    }
    {
        struct RegistryGuard {
            DistributedNotificationServices& s;
            explicit RegistryGuard(DistributedNotificationServices& services):s(services){if(s.lock_registry)s.lock_registry(s.context);}
            ~RegistryGuard(){if(s.unlock_registry)s.unlock_registry(s.context);}
        } guard(services_);
        for (const auto& center : services_.centers(services_.context))
            if (center) center->post(name, sender, user_info, mode, mask);
    }
    if (!services_.is_main_thread(services_.context)) services_.wake_main_loop(services_.context);
    return true;
}

} // namespace elastik_state
