#include "rainfall/render/backend.h"
#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/gpu/cache_io.h"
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

#include <climits>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef GL_NUM_PROGRAM_BINARY_FORMATS
#define GL_NUM_PROGRAM_BINARY_FORMATS 0x87FE
#endif
#ifndef GL_PROGRAM_BINARY_LENGTH
#define GL_PROGRAM_BINARY_LENGTH 0x8741
#endif
#ifndef GL_PROGRAM_BINARY_RETRIEVABLE_HINT
#define GL_PROGRAM_BINARY_RETRIEVABLE_HINT 0x8257
#endif

namespace rainfall::gl {
namespace {
struct GPUCachedShaderEntry {
    GLuint vs;
    GLuint fs;
    u32    numSamplers;
};

using GetProgramBinaryProc = void (GLAD_API_PTR *)(GLuint program, GLsizei bufSize,
                                                   GLsizei* length, GLenum* binaryFormat,
                                                   void* binary);
using ProgramBinaryProc = void (GLAD_API_PTR *)(GLuint program, GLenum binaryFormat,
                                                const void* binary, GLsizei length);
using ProgramParameteriProc = void (GLAD_API_PTR *)(GLuint program, GLenum pname, GLint value);

constexpr u32 kProgramBinaryMagic = 0x474C5042u;
constexpr u32 kProgramBinarySchemaVersion = 1u;

struct ProgramBinaryHeader {
    u32 magic;
    u32 schemaVersion;
    u64 driverSigHash;
    u64 programKey;
    u32 binaryFormat;
    u32 binarySize;
};
static_assert(sizeof(ProgramBinaryHeader) == 32);
}
} // namespace rainfall::gl

namespace rainfall {
using HostString = std::basic_string<char, std::char_traits<char>, rainfall::HostAllocator<char> >;
} // namespace rainfall

namespace rainfall::gl {
static rainfall::shader::CacheEnvelope<GPUCachedShaderEntry> s_shaderCacheEnvelope;
static auto& s_shaderCache = s_shaderCacheEnvelope.cache();
static rainfall::shader::CacheEnvelope<GLuint> s_programCacheEnvelope;
static auto& s_programCache = s_programCacheEnvelope.cache();
static rainfall::HostString s_customVSSource;
static rainfall::HostString s_customFSSource;

static GetProgramBinaryProc  s_getProgramBinary  = nullptr;
static ProgramBinaryProc     s_programBinary     = nullptr;
static ProgramParameteriProc s_programParameteri = nullptr;
static bool                  s_programBinarySupported = false;
static u64                   s_driverSigHash          = 0;
static char                  s_programCacheDir[512]   = {};
static u32                   s_programBinaryHits      = 0;
static u32                   s_programLinks           = 0;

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

static u64 programDiskKey(u64 hash, bool reversedDepth, u64 customSourceHash) {
    u64 key = shaderCacheKey(hash, reversedDepth);
    if (customSourceHash != 0) {
        key ^= customSourceHash * 0x9e3779b97f4a7c15ULL;
        key ^= key >> 33;
        key *= 0xff51afd7ed558ccdULL;
        key ^= key >> 29;
    }
    return key;
}

static u64 computeDriverSignatureHash() {
    auto safeStr = [](GLenum name) -> const char* {
        const GLubyte* s = glGetString(name);
        return s ? reinterpret_cast<const char*>(s) : "";
    };
    std::string sig;
    sig.reserve(256);
    sig.append(safeStr(GL_VENDOR));
    sig.push_back('\0');
    sig.append(safeStr(GL_RENDERER));
    sig.push_back('\0');
    sig.append(safeStr(GL_VERSION));
    sig.push_back('\0');
    sig.append(safeStr(GL_SHADING_LANGUAGE_VERSION));
    sig.push_back('\0');
    char meta[64];
    snprintf(meta, sizeof(meta), "s=%u;c=%u;p=%u;gles=%d",
             kProgramBinarySchemaVersion, (u32)rainfall::gpu::kCacheVersion,
             (u32)sizeof(void*), RAINFALL_USE_GLES3 ? 1 : 0);
    sig.append(meta);
    return rainfall::hash::hashFnv1a(sig.data(), sig.size());
}

static u64 computeCustomSourceHash(const char* vs, size_t vsLen,
                                   const char* fs, size_t fsLen) {
    if (vsLen == 0 && fsLen == 0)
        return 0;
    std::string combined;
    combined.reserve(vsLen + fsLen + 24);
    if (vsLen > 0) combined.append(vs, vsLen);
    combined.append("\n---VS-FS-SEPARATOR---\n");
    if (fsLen > 0) combined.append(fs, fsLen);
    u64 h = rainfall::hash::hashFnv1a(combined.data(), combined.size());
    return h != 0 ? h : 1ULL;
}

static u64 activeCustomSourceHash() {
    return computeCustomSourceHash(s_customVSSource.c_str(), s_customVSSource.size(),
                                   s_customFSSource.c_str(), s_customFSSource.size());
}

static u64 effectiveCustomSourceHash() {
    const u64 envHash = s_programCacheEnvelope.currentSourceHash();
    return envHash != 0 ? envHash : activeCustomSourceHash();
}

static void drainGLErrors() {
    while (glGetError() != GL_NO_ERROR) {
    }
}

static bool buildProgramBinaryPath(char* out, size_t outSize, u64 diskKey) {
    if (!s_programCacheDir[0] || !out || outSize == 0) {
        if (out && outSize) out[0] = '\0';
        return false;
    }
    int n = snprintf(out, outSize, "%s/gl_prog_v%u_%016llx_%016llx.bin",
                     s_programCacheDir, (u32)rainfall::gpu::kCacheVersion,
                     (unsigned long long)s_driverSigHash,
                     (unsigned long long)diskKey);
    if (n < 0 || (size_t)n >= outSize) {
        out[0] = '\0';
        return false;
    }
    return true;
}

void programCacheSetProcs(const ProgramBinaryProcs& procs) {
    s_getProgramBinary  = reinterpret_cast<GetProgramBinaryProc>(procs.getProgramBinary);
    s_programBinary     = reinterpret_cast<ProgramBinaryProc>(procs.programBinary);
    s_programParameteri = reinterpret_cast<ProgramParameteriProc>(procs.programParameteri);
}

void programCacheInit(const char* cacheDir) {
    s_programBinarySupported = false;
    s_driverSigHash = 0;
    s_programBinaryHits = 0;
    s_programLinks = 0;
    if (!cacheDir || !cacheDir[0]) {
        s_programCacheDir[0] = '\0';
        return;
    }
    snprintf(s_programCacheDir, sizeof(s_programCacheDir), "%s", cacheDir);

    if (s_getProgramBinary && s_programBinary && s_programParameteri) {
        drainGLErrors();
        GLint numFormats = 0;
        glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &numFormats);
        if (glGetError() == GL_NO_ERROR && numFormats > 0) {
            s_driverSigHash = computeDriverSignatureHash();
            s_programBinarySupported = true;
            rainfall::logging::info("gl", "program binary cache enabled (%d formats)", (int)numFormats);
            return;
        }
        drainGLErrors();
    }
    rainfall::logging::info("gl", "program binary cache unavailable");
}

void programCacheGetCounts(u32* outBinaryHits, u32* outLinks) {
    if (outBinaryHits) *outBinaryHits = s_programBinaryHits;
    if (outLinks) *outLinks = s_programLinks;
}

u64 customShaderSourceHash() {
    return effectiveCustomSourceHash();
}
} // namespace rainfall::gl


namespace rainfall::gpu {
void switchShaderCacheGL(u64 newSourceHash) {
    rainfall::gl::s_shaderCacheEnvelope.switchCache(newSourceHash);
    rainfall::gl::s_programCacheEnvelope.switchCache(newSourceHash);
}
} // namespace rainfall::gpu


namespace rainfall::gl {
GLuint compileShaderStage(GLenum type, const char* src);

void shaderInit() {
    s_shaderCacheEnvelope.clear([](GPUCachedShaderEntry&) {});
    s_programCacheEnvelope.clear([](GLuint) {});
    const u64 customHash = activeCustomSourceHash();
    if (customHash != 0) {
        s_shaderCacheEnvelope.switchCache(customHash);
        s_programCacheEnvelope.switchCache(customHash);
    }
}

void shaderDiscardWithoutContext() {
    s_programCacheEnvelope.clear([](GLuint) {});
    s_shaderCacheEnvelope.clear([](GPUCachedShaderEntry&) {});
    s_programBinarySupported = false;
    s_driverSigHash = 0;
    s_programCacheDir[0] = '\0';
}

void shaderShutdown() {
    s_programCacheEnvelope.clear([](GLuint prog) {
        if (prog) glDeleteProgram(prog);
    });
    s_shaderCacheEnvelope.clear([](GPUCachedShaderEntry& entry) {
        if (entry.vs) glDeleteShader(entry.vs);
        if (entry.fs) glDeleteShader(entry.fs);
    });
    s_programBinarySupported = false;
    s_driverSigHash = 0;
    s_programCacheDir[0] = '\0';
}
} // namespace rainfall::gl


void rainfall::backend::GL::shaderShutdown() {
    rainfall::gl::shaderShutdown();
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

static GLuint tryLoadProgramBinary(u64 diskKey) {
    if (!s_programBinarySupported || !s_programCacheDir[0])
        return 0;

    char path[768];
    if (!buildProgramBinaryPath(path, sizeof(path), diskKey))
        return 0;

    void* blobData = nullptr;
    size_t blobSize = 0;
    if (!rainfall::cache::blobRead(path, &blobData, &blobSize))
        return 0;

    if (blobSize < sizeof(ProgramBinaryHeader)) {
        rainfall::cache::blobFree(blobData);
        rainfall::cache::blobRemove(path);
        return 0;
    }

    ProgramBinaryHeader hdr;
    memcpy(&hdr, blobData, sizeof(hdr));
    if (hdr.magic != kProgramBinaryMagic ||
        hdr.schemaVersion != kProgramBinarySchemaVersion ||
        hdr.driverSigHash != s_driverSigHash ||
        hdr.programKey != diskKey ||
        hdr.binarySize == 0 ||
        hdr.binarySize > (u32)INT_MAX ||
        sizeof(ProgramBinaryHeader) + (size_t)hdr.binarySize != blobSize) {
        rainfall::cache::blobFree(blobData);
        rainfall::cache::blobRemove(path);
        return 0;
    }

    GLuint prog = glCreateProgram();
    if (!prog) {
        rainfall::cache::blobFree(blobData);
        return 0;
    }

    drainGLErrors();
    const u8* payload = static_cast<const u8*>(blobData) + sizeof(ProgramBinaryHeader);
    s_programBinary(prog, (GLenum)hdr.binaryFormat, payload, (GLsizei)hdr.binarySize);
    GLenum err = glGetError();
    GLint linked = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    rainfall::cache::blobFree(blobData);

    if (err != GL_NO_ERROR || linked != GL_TRUE) {
        drainGLErrors();
        glDeleteProgram(prog);
        rainfall::cache::blobRemove(path);
        return 0;
    }

    configureProgramBindings(prog);
    s_programBinaryHits++;
    return prog;
}

static void saveProgramBinary(u64 diskKey, GLuint prog) {
    if (!s_programBinarySupported || !s_programCacheDir[0] || !prog)
        return;

    char path[768];
    if (!buildProgramBinaryPath(path, sizeof(path), diskKey))
        return;

    drainGLErrors();
    GLint binLen = 0;
    glGetProgramiv(prog, GL_PROGRAM_BINARY_LENGTH, &binLen);
    if (glGetError() != GL_NO_ERROR || binLen <= 0) {
        drainGLErrors();
        return;
    }

    std::vector<u8> buf(sizeof(ProgramBinaryHeader) + (size_t)binLen);
    GLsizei written = 0;
    GLenum format = 0;
    s_getProgramBinary(prog, (GLsizei)binLen, &written, &format,
                       buf.data() + sizeof(ProgramBinaryHeader));
    if (glGetError() != GL_NO_ERROR || written <= 0 || written > binLen) {
        drainGLErrors();
        return;
    }

    ProgramBinaryHeader hdr = {};
    hdr.magic = kProgramBinaryMagic;
    hdr.schemaVersion = kProgramBinarySchemaVersion;
    hdr.driverSigHash = s_driverSigHash;
    hdr.programKey = diskKey;
    hdr.binaryFormat = (u32)format;
    hdr.binarySize = (u32)written;
    memcpy(buf.data(), &hdr, sizeof(hdr));

    rainfall::cache::blobWrite(path, buf.data(), sizeof(ProgramBinaryHeader) + (size_t)written);
}

static GLuint linkCachedProgram(GLuint vs, GLuint fs, bool retrievable) {
    GLuint prog = glCreateProgram();
    if (!prog) return 0;
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    if (retrievable && s_programParameteri) {
        s_programParameteri(prog, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    }
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        rainfall::logging::error("gl", "program link error:\n%s", log);
        glDeleteProgram(prog);
        return 0;
    }
    glDetachShader(prog, vs);
    glDetachShader(prog, fs);
    configureProgramBindings(prog);
    return prog;
}

unsigned int programGetOrCreate(u64 hash, const shader::Config* config) {
    const bool reversedDepth = rainfall::gl::reversedDepthActive();
    const u64 cacheKey = shaderCacheKey(hash, reversedDepth);
    auto it = s_programCache.find(cacheKey);
    if (it != s_programCache.end()) {
        return it->second;
    }

    const u64 diskKey = programDiskKey(hash, reversedDepth, effectiveCustomSourceHash());
    GLuint prog = tryLoadProgramBinary(diskKey);
    if (prog) {
        s_programCache[cacheKey] = prog;
        return prog;
    }

    GLuint vs = 0, fs = 0;
    if (!shaderGetOrCreate(hash, config, &vs, &fs, nullptr))
        return 0;

    const bool wantBinary = s_programBinarySupported && s_programCacheDir[0] != '\0';
    prog = linkCachedProgram(vs, fs, wantBinary);
    if (!prog)
        return 0;

    s_programLinks++;
    if (wantBinary) {
        saveProgramBinary(diskKey, prog);
    }
    s_programCache[cacheKey] = prog;
    return prog;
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
    const u64 newHash = rainfall::gl::computeCustomSourceHash(
        newVSSource.c_str(), newVSSource.size(),
        newFSSource.c_str(), newFSSource.size());

    // Cache switches and custom-source updates touch only CPU state; serialize on s_glContextMutex
    // so they remain race-free and in sync even pre-init or when makeGLCurrent cannot bind.
    rainfall::gl::lockContextMutex();
    if (newVSSource != rainfall::gl::s_customVSSource.c_str() ||
        newFSSource != rainfall::gl::s_customFSSource.c_str()) {
        rainfall::gl::s_customVSSource.assign(newVSSource.c_str(), newVSSource.size());
        rainfall::gl::s_customFSSource.assign(newFSSource.c_str(), newFSSource.size());
        rainfall::gpu::switchShaderCacheGL(newHash);
        rainfall::gpu::switchPipelineCacheGL(newHash);
    }
    rainfall::gl::unlockContextMutex();
}

void rainfall::backend::GL::precompileCustomHLSLSources(const char* vsSource, const char* fsSource) {
    (void)vsSource; (void)fsSource;
}
