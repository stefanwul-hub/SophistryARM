#pragma once

#include "OriginalProgramSamples.h"

namespace elastik_state {

class MappingSampleBinding;

// Serialized render-cache and GN notification boundaries. request may call
// set_rendering(true) before returning a null sample for a queued render.
// Samples returned by these callbacks must be initialized and owned.
struct MappingSampleServices {
    void* context;
    OpenedSample (*request)(void*, MappingSampleBinding&, std::u16string_view key);
    void (*detach)(void*, MappingSampleBinding&);
    OpenedSample (*lookup)(void*, std::u16string_view key);
    void (*observe_ready)(void*, MappingSampleBinding&, bool enabled);
    // Runtime sample-handle/cache-client bookkeeping at file replacement.
    void (*replace_file)(void*, MappingSampleBinding&, const OpenedSample& old_sample, const OpenedSample& new_sample);
    void (*file_changed)(void*, MappingSampleBinding&);
    // Optional native client preparation after file replacement, before
    // committing the newly computed inclusive loop indices.
    void (*prepare_clients)(void*,MappingSampleBinding&,int first,int last)=nullptr;
};

struct MappingSampleInput {
    ProgramSamplePreparation prepared;
    float start_degree = 0.0f;
    float stop_degree = 0.0f;
};

// Selection policy of 0x14bcd4, waiting changes in 0x14bb38 and the ready
// notification handler 0x14bc5c. File services and observer delivery are bound
// by the host. Callbacks and calls to this object are serialized. The host
// removes job/notification registrations before destroying this object.
class MappingSampleBinding {
public:
    explicit MappingSampleBinding(MappingSampleServices services) : services_(services) {}
    MappingSampleBinding(const MappingSampleBinding&) = delete;
    MappingSampleBinding& operator=(const MappingSampleBinding&) = delete;
    MappingSampleBinding(MappingSampleBinding&&) = delete;
    MappingSampleBinding& operator=(MappingSampleBinding&&) = delete;
    bool update(MappingSampleInput);
    bool set_rendering(bool enabled);
    bool notification(std::u16string_view name);
    // Original 0x14af3e after changing the mapping's degree fields. Recompute
    // client requests/derived bounds without replacing the opened file.
    bool set_loop_degrees(float first,float last);
    const OpenedSample& active_sample() const noexcept { return active_; }
    const ProgramSamplePreparation& preparation() const noexcept { return input_.prepared; }
    bool rendering() const noexcept { return rendering_; }
    int loop_start() const noexcept { return first_; }
    int loop_stop() const noexcept { return last_; }
    const std::optional<std::u16string>& cached_key() const noexcept { return key_; }

private:
    bool valid() const noexcept;
    const std::optional<std::u16string>& key();
    void set_file(OpenedSample);
    void prepare_active_bounds();
    MappingSampleServices services_;
    MappingSampleInput input_{};
    OpenedSample active_;
    std::optional<std::u16string> key_;
    bool rendering_ = false;
    int first_ = -1, last_ = -1;
};

} // namespace elastik_state
