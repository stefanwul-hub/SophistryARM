#include "OriginalMappingSampleBinding.h"

#include <utility>

namespace elastik_state {

bool MappingSampleBinding::valid() const noexcept {
    return services_.request && services_.detach && services_.lookup && services_.observe_ready &&
           services_.replace_file && services_.file_changed;
}

const std::optional<std::u16string>& MappingSampleBinding::key() {
    if (!key_ && input_.prepared.plan.kind == SampleTransformKind::Render)
        key_ = input_.prepared.render_cache_key;
    return key_;
}

void MappingSampleBinding::set_file(OpenedSample sample) {
    services_.replace_file(services_.context, *this, active_, sample);
    active_ = std::move(sample);
    prepare_active_bounds();
}

bool MappingSampleBinding::set_loop_degrees(float first,float last){
    if(!valid()||!(first>=0&&first<=360)||!(last>=0&&last<=360))return false;
    input_.start_degree=first;input_.stop_degree=last;prepare_active_bounds();return true;
}

void MappingSampleBinding::prepare_active_bounds(){
    // Clearing the file keeps the previous loop indices in the original.
    if (!active_) return;
    const int frames = elastik_original_file_frame_count(active_->file);
    const auto boundary = [frames](float degree, int zero) {
        return degree == 0.0f || degree == 360.0f ? zero :
            static_cast<int>((static_cast<double>(frames) * degree) / 360.0);
    };
    const int first = boundary(input_.start_degree, 0);
    int last = boundary(input_.stop_degree, frames - 1);
    if (first == last) last = first == 0 ? frames - 1 : first - 1;
    if(services_.prepare_clients)services_.prepare_clients(services_.context,*this,first,last);
    first_=first;last_=last;
}

bool MappingSampleBinding::set_rendering(bool enabled) {
    if (!valid()) return false;
    if (rendering_ == enabled) return true;
    rendering_ = enabled;
    services_.observe_ready(services_.context, *this, enabled);
    if (const auto& current = key()) {
        auto sample = services_.lookup(services_.context, *current);
        if (sample) {
            set_file(std::move(sample));
            services_.file_changed(services_.context, *this);
        }
    }
    return true;
}

bool MappingSampleBinding::notification(std::u16string_view name) {
    if (name != u"renderingReady") return true;
    return set_rendering(false);
}

bool MappingSampleBinding::update(MappingSampleInput input) {
    if (!valid() || (input.prepared.plan.kind != SampleTransformKind::Direct &&
                    input.prepared.plan.kind != SampleTransformKind::Render) ||
        !(input.start_degree >= 0.0f && input.start_degree <= 360.0f) ||
        !(input.stop_degree >= 0.0f && input.stop_degree <= 360.0f)) return false;
    input_ = std::move(input);
    if (input_.prepared.plan.kind == SampleTransformKind::Render) {
        key_.reset();
        if (const auto& current = key()) {
            auto sample = services_.request(services_.context, *this, *current);
            if (!sample) {
                set_file({});
                return true;
            }
            services_.detach(services_.context, *this);
            if (rendering_) set_rendering(false);
            set_file(std::move(sample));
            services_.file_changed(services_.context, *this);
            return true;
        }
    }
    services_.detach(services_.context, *this);
    if (rendering_) set_rendering(false);
    set_file(input_.prepared.source.sample);
    services_.file_changed(services_.context, *this);
    return true;
}

} // namespace elastik_state
