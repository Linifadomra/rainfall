#pragma once

#include <stratus/stratus.h>
#include "rainfall/render/gpu/gpu.h"

namespace rainfall::stratusgpu {

void pipelinesInit(stratus::Device& device, const char* cacheDirectory);
void pipelinesShutdown();

stratus::PipelineHandle clearPipeline();
stratus::PipelineHandle pokeDepthPipeline();
stratus::PipelineHandle blurPipeline();
stratus::PipelineHandle depthCopyPipeline();
bool pipelinesWait();
stratus::PipelineHandle pipelineFor(const rainfall::gpu::FrameData& frame,
                                    const rainfall::gpu::DrawCommand& command);

}  // namespace rainfall::stratusgpu
