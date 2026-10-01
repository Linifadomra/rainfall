#pragma once

#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/gx_internal/shader.h"
#include "dolphin/types.h"

#include <stddef.h>
#include <string>

#define RF_SHADER_GEN_MAX_DRAW_INSTANCES RF_GPU_MAX_DRAW_INSTANCES

/* deko3d fragment-stage layout (must match gpu_pipeline_deko3d.cpp). */
#define RF_SHADER_GEN_DEKO3D_FS_UBO_BINDING 0
#define RF_SHADER_GEN_DEKO3D_FS_PALETTE_BINDING 1
#define RF_SHADER_GEN_DEKO3D_FS_SAMPLER_BINDING_BASE 2

struct RFShaderGenOptions {
    const char* glslVersionPrefix;
    bool explicitBindings;
    int maxDrawInstances;
    bool reversedDepth;
};

std::string rfShaderGenGetTargetHookTag(const std::string& source, const std::string& defaultTag);
void rfShaderGenInjectCustomFragment(std::string& fsSource, const std::string& customFS);
std::string rfShaderGenVertexGLSL(const RFShaderConfig& config, const RFShaderGenOptions& options);
std::string rfShaderGenFragmentGLSL(const RFShaderConfig& config, const RFShaderGenOptions& options, int* outNumSamplers);

#ifdef __cplusplus
extern "C" {
#endif
u64 rfShaderGenFnv1aHashBytes(const void* data, size_t len);
#ifdef __cplusplus
}
#endif
