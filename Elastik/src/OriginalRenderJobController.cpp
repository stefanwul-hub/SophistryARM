#include "OriginalRenderJobController.h"

#include <algorithm>
#include <utility>

namespace elastik_state {

RenderJob::RenderJob(std::u16string key, std::u16string path, ProgramSamplePreparation prepared)
    : key_(std::move(key)), path_(std::move(path)), prepared_(std::move(prepared)) {}

bool RenderJobController::valid() const noexcept {
    return &queued_ != &active_ && services_.lookup && services_.canonical_key && services_.output_path &&
           services_.execute && services_.publish && services_.post_ready;
}

void RenderJobController::add(const RenderJobPtr& job, MappingSampleBinding& mapping) {
    auto& observers = job->observers_;
    if (std::find(observers.begin(), observers.end(), &mapping) == observers.end()) {
        observers.push_back(&mapping);
        mapping.set_rendering(true);
    }
}

void RenderJobController::remove(const RenderJobPtr& job, MappingSampleBinding& mapping) {
    auto& observers = job->observers_;
    const auto found = std::find(observers.begin(), observers.end(), &mapping);
    if (found != observers.end()) {
        observers.erase(found);
        mapping.set_rendering(false);
    }
}

bool RenderJobController::detach(MappingSampleBinding& mapping) {
    if (!valid()) return false;
    const auto matching = [&mapping](const RenderJobTable& table) {
        auto jobs = table.values();
        jobs.erase(std::remove_if(jobs.begin(), jobs.end(), [&mapping](const RenderJobPtr& job) {
            const auto& observers = job->observers_;
            return std::find(observers.begin(), observers.end(), &mapping) == observers.end();
        }), jobs.end());
        return jobs;
    };
    for (const auto& job : matching(active_)) remove(job, mapping);
    for (const auto& job : matching(queued_)) {
        remove(job, mapping);
        if (job->observers_.empty()) queued_.erase(job->key_);
    }
    return true;
}

void RenderJobController::attach(MappingSampleBinding& mapping, std::u16string key) {
    detach(mapping);
    auto job = active_.get(key);
    if (!job) job = queued_.get(key);
    if (job) add(job, mapping);
    else {
        auto path = services_.output_path(services_.context, key);
        job = RenderJobPtr(new RenderJob(key, std::move(path), mapping.preparation()));
        add(job, mapping);
        queued_.set(key, std::move(job));
    }
}

OpenedSample RenderJobController::request(MappingSampleBinding& mapping, std::u16string_view key) {
    if (!valid()) return {};
    auto sample = services_.lookup(services_.context, key);
    if (!sample) attach(mapping, services_.canonical_key(services_.context, key));
    return sample;
}

bool RenderJobController::start_pending() {
    if (!valid()) return false;
    while (const auto key = queued_.first_key()) {
        auto job = queued_.get(*key);
        if (!job) return false;
        active_.set(*key, job);
        queued_.erase(*key);
        services_.execute(services_.context, job);
    }
    return true;
}

bool RenderJobController::complete(const RenderJobPtr& job, OpenedSample result) {
    if (!valid() || !job || job->finished_ || active_.get(job->key_) != job) return false;
    job->finished_ = true;
    services_.publish(services_.context, *job, result);
    active_.erase(job->key_);
    const auto observers = job->observers_;
    for (auto* mapping : observers) services_.post_ready(services_.context, *mapping);
    job->observers_.clear();
    return true;
}

} // namespace elastik_state
