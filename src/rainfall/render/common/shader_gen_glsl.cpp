#include "shader_gen_glsl.h"

#include "dolphin/gx.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/gpu/gpu.h"
#include "shader_gen_common.h"
#include "shader_gen_dialect.h"

#include <stdarg.h>
#include <sstream>
#include <string>

static int rfShaderGenResolveMaxDrawInstances(const RFShaderGenOptions& options) {
    return options.maxDrawInstances > 0 ? options.maxDrawInstances : RF_SHADER_GEN_MAX_DRAW_INSTANCES;
}

static rainfall::shader::RFShaderGenTarget rfShaderGenMakeGLSLTarget(const RFShaderGenOptions& options) {
    rainfall::shader::RFShaderGenTarget target;
    target.language = RF_SHADER_LANG_GLSL;
    target.explicitBindings = options.explicitBindings;
    target.reversedDepth = options.reversedDepth;
    target.maxDrawInstances = rfShaderGenResolveMaxDrawInstances(options);
    target.velocityMRT = false;
    return target;
}

/* ── Vertex shader generator ─────────────────────────────────────────── */

std::string rfShaderGenVertexGLSL(const RFShaderConfig& config, const RFShaderGenOptions& options) {
    std::string source = options.glslVersionPrefix;
    source += "\n";
    source += rainfall::shader::rfShaderGenVertexShader(config, rfShaderGenMakeGLSLTarget(options));
    return source;
}

/* ── Fragment shader generator ───────────────────────────────────────── */
std::string rfShaderGenFragmentGLSL(const RFShaderConfig& config, const RFShaderGenOptions& options, int* outNumSamplers) {
    std::string source = options.glslVersionPrefix;
    source += "\n";
    source += rainfall::shader::rfShaderGenFragmentShader(config, rfShaderGenMakeGLSLTarget(options),
                                                          outNumSamplers);
    return source;
}

extern "C" u64 rfShaderGenFnv1aHashBytes(const void* data, size_t len) {
    const u8* bytes = (const u8*)data;
    u64 hash = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < len; i++) {
        hash ^= bytes[i];
        hash *= 0x100000001b3ULL;
    }
    return hash;
}
