#include "OriginalClassicSampleProcessor.h"
#include "OriginalElasticStream.h"

#include <cmath>

namespace elastik_state {
namespace {
struct ClassicProcessor {
    float sample_rate;
    int quality;
    ElasticClassicStream stream;
    static bool ratios(void* context, float stretch, float pitch) {
        auto& self = *static_cast<ClassicProcessor*>(context);
        return self.stream.initialize_preserving_stretch(512, 2, self.sample_rate, self.quality, stretch, pitch);
    }
    static int required(void* context) { return static_cast<ClassicProcessor*>(context)->stream.required_frames(); }
    static int process(void* context, const float* const* input, int frames, float* const* output) {
        return static_cast<ClassicProcessor*>(context)->stream.process(input, frames, output);
    }
    static int drain(void* context, float* const* output) {
        return static_cast<ClassicProcessor*>(context)->stream.drain(output);
    }
};
}
ProgramSampleRenderResult render_classic_program_sample(const ElastikOriginalSampleFile& source,
                                                        const ProgramSampleRenderPlan& plan) {
    if (plan.processor_mode != 2 && plan.processor_mode != 3) return {SampleRenderStatus::InvalidProcessor, {}};
    // Same rate domain as the original factory 0x22f910.
    const float rate = static_cast<float>(source.sample_rate);
    if (!std::isfinite(rate) || rate < 11025.0f || rate > 384000.0f) {
        return {SampleRenderStatus::InvalidProcessor, {}};
    }
    ClassicProcessor backend{rate, plan.processor_mode - 2, {}};
    return render_program_sample(source, plan,
        {&backend, ClassicProcessor::ratios, ClassicProcessor::required, ClassicProcessor::process, ClassicProcessor::drain});
}
} // namespace elastik_state
