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

#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>

namespace rainfall::gl {
namespace {
struct GPUCachedShaderEntry {
    GLuint vs;
    GLuint fs;
    u32    numSamplers;
};
}
} // namespace rainfall::gl

namespace rainfall {
using HostString = std::basic_string<char, std::char_traits<char>, rainfall::HostAllocator<char> >;
} // namespace rainfall

namespace rainfall::gl {
static rainfall::shader::CacheEnvelope<GPUCachedShaderEntry> s_shaderCacheEnvelope;
static auto& s_shaderCache = s_shaderCacheEnvelope.cache();
static rainfall::HostString s_customVSSource;
static rainfall::HostString s_customFSSource;

static const rainfall::shadergen::Options kGLShaderGenOptions = {
    rainfall::gl::kGlslVersion,
    false,
    rainfall::shadergen::kMaxDrawInstances,
    false,
};

static const rainfall::shadergen::Options kGLReversedDepthShaderGenOptions = {
    rainfall::gl::kGlslVersion,
    false,
    rainfall::shadergen::kMaxDrawInstances,
    true,
};
} // namespace rainfall::gl


namespace rainfall::gl {
static u64 shaderCacheKey(u64 hash, bool reversedDepth) {
    return reversedDepth ? (hash ^ 0x9e3779b97f4a7c15ULL) : hash;
}
} // namespace rainfall::gl


namespace rainfall::gpu {
void switchShaderCacheGL(u64 newSourceHash) {
    rainfall::gl::s_shaderCacheEnvelope.switchCache(newSourceHash);
}
} // namespace rainfall::gpu


namespace rainfall::gl {
GLuint compileShaderStage(GLenum type, const char* src);

void shaderInit() {
    s_shaderCache.clear();
}
} // namespace rainfall::gl


void rainfall::backend::GL::shaderShutdown() {
    rainfall::gl::s_shaderCacheEnvelope.clear([](rainfall::gl::GPUCachedShaderEntry& entry) {
        if (entry.vs) glDeleteShader(entry.vs);
        if (entry.fs) glDeleteShader(entry.fs);
    });
}

namespace rainfall::gl {
void shaderPrecompile() {
}

bool shaderGetOrCreate(u64 hash, const shader::Config* config,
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
    const shadergen::Options& genOptions =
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
                                                      shader::Lang::Glsl);

    GLuint vs = rainfall::gl::compileShaderStage(GL_VERTEX_SHADER,   vsSource.c_str());
    GLuint fs = rainfall::gl::compileShaderStage(GL_FRAGMENT_SHADER, fsSource.c_str());

    if (!vs || !fs) {
        static int s_failLog = 0;
        if (s_failLog++ < 10) {
            rainfall::logging::error("gl", "FAILED hash=%llx", (unsigned long long)hash);
            if (!vs) rainfall::logging::error("gl", "VS SOURCE:\n%s", vsSource.c_str());
            if (!fs) rainfall::logging::error("gl", "FS SOURCE:\n%s", fsSource.c_str());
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
int shaderGetCacheSize() {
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

void rainfall::backend::GL::shaderInit() { rainfall::gl::shaderInit(); }
void rainfall::backend::GL::shaderPrecompile() { rainfall::gl::shaderPrecompile(); }

bool rainfall::backend::GL::shaderGetOrCreate(u64 hash,
                                    const rainfall::shader::Config* config,
                                    rainfall::gpu::Handle* outVS, rainfall::gpu::Handle* outFS,
                                    u32* outNumSamplers) {
    if (!rainfall::gl::acquireContext()) return false;
    GLuint vs = 0, fs = 0;
    bool ok = rainfall::gl::shaderGetOrCreate(hash, config, &vs, &fs, outNumSamplers);
    rainfall::gl::releaseContext();
    if (outVS) *outVS = (rainfall::gpu::Handle)vs;
    if (outFS) *outFS = (rainfall::gpu::Handle)fs;
    return ok;
}

namespace rainfall::gpu {
void switchPipelineCacheGL(u64 newSourceHash);
} // namespace rainfall::gpu


void rainfall::backend::GL::setCustomHLSLSource(const char* source) {
    setCustomHLSLSources(nullptr, source);
}

void rainfall::backend::GL::precompileCustomHLSL(const char* source) {
    precompileCustomHLSLSources(nullptr, source);
}

void rainfall::backend::GL::setCustomHLSLSources(const char* vsSource, const char* fsSource) {
    std::string newVSSource = vsSource ? vsSource : "";
    std::string newFSSource = fsSource ? fsSource : "";
    if (newVSSource == rainfall::gl::s_customVSSource.c_str() && newFSSource == rainfall::gl::s_customFSSource.c_str()) {
        return;
    }

    std::string combined = newVSSource + "\n---VS-FS-SEPARATOR---\n" + newFSSource;
    u64 newHash = rainfall::hash::hashFnv1a(combined.c_str(), combined.length());

    if (rainfall::gl::acquireContext()) {
        rainfall::gpu::switchShaderCacheGL(newHash);
        rainfall::gpu::switchPipelineCacheGL(newHash);
        rainfall::gl::releaseContext();
    }

    rainfall::gl::s_customVSSource.assign(newVSSource.c_str(), newVSSource.size());
    rainfall::gl::s_customFSSource.assign(newFSSource.c_str(), newFSSource.size());
}

void rainfall::backend::GL::precompileCustomHLSLSources(const char* vsSource, const char* fsSource) {
    (void)vsSource; (void)fsSource;
}
