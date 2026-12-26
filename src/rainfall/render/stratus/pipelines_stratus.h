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
stratus::PipelineHandle depthColorCopyPipeline();
bool pipelinesWait();
uint64_t pipelineHash(uint64_t shader, u8 primitive, const rainfall::gpu::RenderState* state);
stratus::PipelineHandle pipelineFor(const rainfall::gpu::FrameData& frame,
                                    const rainfall::gpu::DrawCommand& command,
                                    bool depthStencil = true);

}  // namespace rainfall::stratusgpu
