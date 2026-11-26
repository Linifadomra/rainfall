#include "rainfall/render/backend.h"
#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/gpu/gpu_hash.h"
#include "rainfall/render/gpu/shader_cache_envelope.h"
#include "rainfall/render/rf_host_alloc.h"
#include "backend_gl_internal.h"
#include "rainfall/render/common/shader_gen_glsl.h"
#include "backend_gl.h"
#include "rainfall/log.h"
#include "rainfall/dev/stats.h"

#include <glad/glad.h>

#include <stdio.h>
#include <string.h>
#include <string>
#include <unordered_map>

namespace {
struct GPUCachedShaderEntry {
    GLuint vs;
    GLuint fs;
    u32    numSamplers;
};
}
using RFHostString = std::basic_string<char, std::char_traits<char>, RFHostAllocator<char> >;

static RFShaderCacheEnvelope<GPUCachedShaderEntry> s_shaderCacheEnvelope;
static auto& s_shaderCache = s_shaderCacheEnvelope.cache();
static RFHostString s_customVSSource;
static RFHostString s_customFSSource;

static const RFShaderGenOptions kGLShaderGenOptions = {
    RF_GL_GLSL_VERSION,
    false,
    RF_SHADER_GEN_MAX_DRAW_INSTANCES,
    false,
};

static const RFShaderGenOptions kGLReversedDepthShaderGenOptions = {
    RF_GL_GLSL_VERSION,
    false,
    RF_SHADER_GEN_MAX_DRAW_INSTANCES,
    true,
};

namespace rainfall::gl {
static u64 shaderCacheKey(u64 hash, bool reversedDepth) {
    return reversedDepth ? (hash ^ 0x9e3779b97f4a7c15ULL) : hash;
}
} // namespace rainfall::gl


namespace rainfall::gpu {
void switchShaderCacheGL(u64 newSourceHash) {
    s_shaderCacheEnvelope.switchCache(newSourceHash);
}
} // namespace rainfall::gpu


namespace rainfall::gl {
GLuint compileShaderStage(GLenum type, const char* src);
} // namespace rainfall::gl


extern "C" void gl_shaderInit() {
    s_shaderCache.clear();
}

void RFBackendGL::shaderShutdown() {
    s_shaderCacheEnvelope.clear([](GPUCachedShaderEntry& entry) {
        if (entry.vs) glDeleteShader(entry.vs);
        if (entry.fs) glDeleteShader(entry.fs);
    });
}

extern "C" void gl_shaderPrecompile() {
}

namespace rainfall::gl {
bool shaderGetOrCreate(u64 hash, const RFShaderConfig* config,
                                        GLuint* outVS, GLuint* outFS,
                                        u32* outNumSamplers) {
    const bool reversedDepth = rainfall::gl::reversedDepthActive();
    const u64 cacheKey = rainfall::gl::shaderCacheKey(hash, reversedDepth);
    auto it = s_shaderCache.find(cacheKey);
    if (it != s_shaderCache.end()) {
        if (outVS) *outVS = it->second.vs;
        if (outFS) *outFS = it->second.fs;
        if (outNumSamplers) *outNumSamplers = it->second.numSamplers;
        return true;
    }

    if (!config) return false;

    int numSamplersInt = 0;
    const RFShaderGenOptions& genOptions =
        reversedDepth ? kGLReversedDepthShaderGenOptions : kGLShaderGenOptions;
    std::string vsSource = rainfall::shadergen::vertexGLSL(*config, genOptions);
    std::string fsSource = rainfall::shadergen::fragmentGLSL(*config, genOptions, &numSamplersInt);

    if (!s_customVSSource.empty()) {
        size_t pos = vsSource.find("// INJECT_BEFORE_TRANSFORM");
        if (pos != std::string::npos) {
            std::string injection = "\n#define float3 vec3\n#define float4 vec4\n#define float2 vec2\n#define float1 float\n#define saturate(x) clamp(x, 0.0, 1.0)\n#define lerp(a,b,c) mix(a,b,c)\n" + std::string(s_customVSSource.c_str()) + "\n";
            vsSource.insert(pos + strlen("// INJECT_BEFORE_TRANSFORM"), injection);
        }
    }
    rainfall::shader::injectCustomFragment(fsSource, std::string(s_customFSSource.c_str()),
                                                      RF_SHADER_LANG_GLSL);

    GLuint vs = rainfall::gl::compileShaderStage(GL_VERTEX_SHADER,   vsSource.c_str());
    GLuint fs = rainfall::gl::compileShaderStage(GL_FRAGMENT_SHADER, fsSource.c_str());

    if (!vs || !fs) {
        static int s_failLog = 0;
        if (s_failLog++ < 10) {
            RF_ERROR("gl", "FAILED hash=%llx", (unsigned long long)hash);
            if (!vs) RF_ERROR("gl", "VS SOURCE:\n%s", vsSource.c_str());
            if (!fs) RF_ERROR("gl", "FS SOURCE:\n%s", fsSource.c_str());
        }
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }

    GPUCachedShaderEntry entry = { vs, fs, (u32)numSamplersInt };
    s_shaderCache[cacheKey] = entry;
#if RAINFALL_DEV_MODE
    rainfall::dev::statsRecordShaderCompile();
#endif
    if (outVS) *outVS = vs;
    if (outFS) *outFS = fs;
    if (outNumSamplers) *outNumSamplers = (u32)numSamplersInt;
    return true;
}
} // namespace rainfall::gl


// Stubs so dev mode doesn't fail linking
#if RAINFALL_DEV_MODE && !HAS_SHADERCROSS && !HAS_SDL3_GPU
namespace rainfall::dev {
int shaderGetCacheSize(void) {
    return 0;
}

int shaderGetCacheEntries(u64* outHashes, int maxEntries) {
    int count = 0;
    return count;
}

const char* shaderGetVertexSource(u64 hash) {
    return nullptr;
}

const char* shaderGetFragmentSource(u64 hash) {
    return nullptr;
}

void shaderGetCacheStats(u32* hits, u32* misses) {
    if (hits) *hits = 0;
    if (misses) *misses = 0;
}
} // namespace rainfall::dev

#endif

void RFBackendGL::shaderInit() { gl_shaderInit(); }
void RFBackendGL::shaderPrecompile() { gl_shaderPrecompile(); }

bool RFBackendGL::shaderGetOrCreate(u64 hash,
                                    const RFShaderConfig* config,
                                    RFGPUHandle* outVS, RFGPUHandle* outFS,
                                    u32* outNumSamplers) {
    if (!rainfall::gl::acquireContext()) return false;
    GLuint vs = 0, fs = 0;
    bool ok = rainfall::gl::shaderGetOrCreate(hash, config, &vs, &fs, outNumSamplers);
    rainfall::gl::releaseContext();
    if (outVS) *outVS = (RFGPUHandle)vs;
    if (outFS) *outFS = (RFGPUHandle)fs;
    return ok;
}

namespace rainfall::gpu {
void switchPipelineCacheGL(u64 newSourceHash);
} // namespace rainfall::gpu


void RFBackendGL::setCustomHLSLSource(const char* source) {
    setCustomHLSLSources(nullptr, source);
}

void RFBackendGL::precompileCustomHLSL(const char* source) {
    precompileCustomHLSLSources(nullptr, source);
}

void RFBackendGL::setCustomHLSLSources(const char* vsSource, const char* fsSource) {
    std::string newVSSource = vsSource ? vsSource : "";
    std::string newFSSource = fsSource ? fsSource : "";
    if (newVSSource == s_customVSSource.c_str() && newFSSource == s_customFSSource.c_str()) {
        return;
    }

    std::string combined = newVSSource + "\n---VS-FS-SEPARATOR---\n" + newFSSource;
    u64 newHash = rainfall::hash::hashFnv1a(combined.c_str(), combined.length());

    if (rainfall::gl::acquireContext()) {
        rainfall::gpu::switchShaderCacheGL(newHash);
        rainfall::gpu::switchPipelineCacheGL(newHash);
        rainfall::gl::releaseContext();
    }

    s_customVSSource.assign(newVSSource.c_str(), newVSSource.size());
    s_customFSSource.assign(newFSSource.c_str(), newFSSource.size());
}

void RFBackendGL::precompileCustomHLSLSources(const char* vsSource, const char* fsSource) {
    (void)vsSource; (void)fsSource;
}
