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

static u64 rfGLShaderCacheKey(u64 hash, bool reversedDepth) {
    return reversedDepth ? (hash ^ 0x9e3779b97f4a7c15ULL) : hash;
}

extern "C" void rfGPUSwitchShaderCacheGL(u64 newSourceHash) {
    s_shaderCacheEnvelope.switchCache(newSourceHash);
}

extern "C" GLuint rfGLCompileShaderStage(GLenum type, const char* src);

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

extern "C" bool rfGLShaderGetOrCreate(u64 hash, const RFShaderConfig* config,
                                        GLuint* outVS, GLuint* outFS,
                                        u32* outNumSamplers) {
    const bool reversedDepth = rfGLReversedDepthActive();
    const u64 cacheKey = rfGLShaderCacheKey(hash, reversedDepth);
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
    std::string vsSource = rfShaderGenVertexGLSL(*config, genOptions);
    std::string fsSource = rfShaderGenFragmentGLSL(*config, genOptions, &numSamplersInt);

    if (!s_customVSSource.empty()) {
        size_t pos = vsSource.find("// INJECT_BEFORE_TRANSFORM");
        if (pos != std::string::npos) {
            std::string injection = "\n#define float3 vec3\n#define float4 vec4\n#define float2 vec2\n#define float1 float\n#define saturate(x) clamp(x, 0.0, 1.0)\n#define lerp(a,b,c) mix(a,b,c)\n" + std::string(s_customVSSource.c_str()) + "\n";
            vsSource.insert(pos + strlen("// INJECT_BEFORE_TRANSFORM"), injection);
        }
    }
    rainfall::shader::rfShaderGenInjectCustomFragment(fsSource, std::string(s_customFSSource.c_str()),
                                                      RF_SHADER_LANG_GLSL);

    GLuint vs = rfGLCompileShaderStage(GL_VERTEX_SHADER,   vsSource.c_str());
    GLuint fs = rfGLCompileShaderStage(GL_FRAGMENT_SHADER, fsSource.c_str());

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

// Stubs so dev mode doesn't fail linking
#if RAINFALL_DEV_MODE && !HAS_SHADERCROSS && !HAS_SDL3_GPU
extern "C" int rfDevShaderGetCacheSize(void) {
    return 0;
}

extern "C" int rfDevShaderGetCacheEntries(u64* outHashes, int maxEntries) {
    int count = 0;
    return count;
}

extern "C" const char* rfDevShaderGetVertexSource(u64 hash) {
    return nullptr;
}

extern "C" const char* rfDevShaderGetFragmentSource(u64 hash) {
    return nullptr;
}

extern "C" void rfDevShaderGetCacheStats(u32* hits, u32* misses) {
    if (hits) *hits = 0;
    if (misses) *misses = 0;
}
#endif

void RFBackendGL::shaderInit() { gl_shaderInit(); }
void RFBackendGL::shaderPrecompile() { gl_shaderPrecompile(); }

bool RFBackendGL::shaderGetOrCreate(u64 hash,
                                    const RFShaderConfig* config,
                                    RFGPUHandle* outVS, RFGPUHandle* outFS,
                                    u32* outNumSamplers) {
    if (!rfGLAcquireContext()) return false;
    GLuint vs = 0, fs = 0;
    bool ok = rfGLShaderGetOrCreate(hash, config, &vs, &fs, outNumSamplers);
    rfGLReleaseContext();
    if (outVS) *outVS = (RFGPUHandle)vs;
    if (outFS) *outFS = (RFGPUHandle)fs;
    return ok;
}

extern "C" void rfGPUSwitchPipelineCacheGL(u64 newSourceHash);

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
    u64 newHash = rfHashFnv1a(combined.c_str(), combined.length());

    if (rfGLAcquireContext()) {
        rfGPUSwitchShaderCacheGL(newHash);
        rfGPUSwitchPipelineCacheGL(newHash);
        rfGLReleaseContext();
    }

    s_customVSSource.assign(newVSSource.c_str(), newVSSource.size());
    s_customFSSource.assign(newFSSource.c_str(), newFSSource.size());
}

void RFBackendGL::precompileCustomHLSLSources(const char* vsSource, const char* fsSource) {
    (void)vsSource; (void)fsSource;
}
