#pragma once

#include "OriginalProgramSampleRender.h"

namespace elastik_state {

// Factory selectors 2 and 3 use the classic processor with quality modes 0
// and 1, respectively. Returns InvalidProcessor for other selectors. The
// rendered sample keeps the source format and uses the ordinary PCM reader.
ProgramSampleRenderResult render_classic_program_sample(const ElastikOriginalSampleFile& source,
                                                        const ProgramSampleRenderPlan& plan);

} // namespace elastik_state
