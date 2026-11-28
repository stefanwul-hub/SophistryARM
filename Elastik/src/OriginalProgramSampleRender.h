#pragma once

#include "OriginalProgramSamples.h"

namespace elastik_state {

// An initialized stereo processor with 512 output frames per process call.
// Its lifetime belongs to the caller. The original elastic DSP implements
// these four operations. A successful process returns >= 0, or -1 at EOF.
// Values below -1 report a processing failure.
struct ProgramSampleProcessor {
    void* context;
    bool (*set_ratios)(void*, float stretch, float pitch);
    int (*required_frames)(void*);
    int (*process)(void*, const float* const* input, int frames, float* const* output);
    int (*drain)(void*, float* const* output);
};

enum class SampleRenderStatus : uint8_t {
    Complete, InvalidInput, SourceUnavailable, ReadFailed, ProcessorFailed, InvalidProcessor, Stalled
};

struct ProgramSampleRenderResult {
    SampleRenderStatus status;
    // Owned, immutable planar PCM exposed through the regular sample reader.
    // A failed render returns an empty handle.
    OpenedSample sample;
    int expected_frames = 0;
    float tail_gain = 0.0f;
};

// Original worker 0x1c4930 and final-block fade 0x1c47a8. The supplied
// processor is created with plan.processor_mode and the source sample rate.
// The caller can publish the returned sample after Complete.
ProgramSampleRenderResult render_program_sample(const ElastikOriginalSampleFile&, const ProgramSampleRenderPlan&,
                                                const ProgramSampleProcessor&);

} // namespace elastik_state
