#pragma once

#include "OriginalMappingSampleBinding.h"

namespace elastik_state {

class RenderJobController;

class RenderJob {
public:
    const std::u16string& key() const noexcept { return key_; }
    const std::u16string& output_path() const noexcept { return path_; }
    const ProgramSamplePreparation& preparation() const noexcept { return prepared_; }
    const std::vector<MappingSampleBinding*>& observers() const noexcept { return observers_; }

private:
    friend class RenderJobController;
    RenderJob(std::u16string key, std::u16string path, ProgramSamplePreparation prepared);
    std::u16string key_, path_;
    ProgramSamplePreparation prepared_;
    std::vector<MappingSampleBinding*> observers_;
    bool finished_ = false;
};

using RenderJobPtr = std::shared_ptr<RenderJob>;

// Host GN dictionary boundary. Snapshot order is the supplied runtime order,
// including first_key(); the controller does not substitute a hash/order policy.
class RenderJobTable {
public:
    virtual ~RenderJobTable() = default;
    virtual RenderJobPtr get(std::u16string_view key) const = 0;
    virtual void set(std::u16string_view key, RenderJobPtr) = 0;
    virtual void erase(std::u16string_view key) = 0;
    virtual std::vector<RenderJobPtr> values() const = 0;
    virtual std::optional<std::u16string> first_key() const = 0;
};

struct RenderJobServices {
    void* context;
    OpenedSample (*lookup)(void*, std::u16string_view key);
    std::u16string (*canonical_key)(void*, std::u16string_view key);
    std::u16string (*output_path)(void*, std::u16string_view key);
    void (*execute)(void*, const RenderJobPtr&);
    void (*publish)(void*, const RenderJob&, const OpenedSample& result);
    void (*post_ready)(void*, MappingSampleBinding&);
};

// Serialized control policy of 0x7a7d8/0x7a71a/0x7a5f0/0x7a8da/0x7b216.
// File/cache services, GN dictionary order and notification delivery are bound
// by the host. execute may complete synchronously or retain its job for later.
// Host callbacks do not throw; mappings outlive all their registrations.
class RenderJobController {
public:
    RenderJobController(RenderJobServices services, RenderJobTable& queued, RenderJobTable& active)
        : services_(services), queued_(queued), active_(active) {}
    RenderJobController(const RenderJobController&) = delete;
    RenderJobController& operator=(const RenderJobController&) = delete;

    OpenedSample request(MappingSampleBinding&, std::u16string_view key);
    bool detach(MappingSampleBinding&);
    bool start_pending();
    bool complete(const RenderJobPtr&, OpenedSample result);

private:
    bool valid() const noexcept;
    void attach(MappingSampleBinding&, std::u16string key);
    static void add(const RenderJobPtr&, MappingSampleBinding&);
    static void remove(const RenderJobPtr&, MappingSampleBinding&);
    RenderJobServices services_;
    RenderJobTable &queued_, &active_;
};

} // namespace elastik_state
