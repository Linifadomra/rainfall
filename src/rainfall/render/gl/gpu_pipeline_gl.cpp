
#include "rainfall/render/backend.h"
#include "rainfall/render/rf_host_alloc.h"
#include "dolphin/gx.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/common/efb_copy_policy.h"
#include "rainfall/render/common/efb_dest_table.h"
#include "rainfall/render/common/gx_render_maps.h"
#include "rainfall/render/common/sampler_cache_key.h"
#include "rainfall/render/common/uniform_matrix_pack.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/render/gpu/pipeline_cache.h"
#include "rainfall/render/gpu/cache_io.h"
#include "backend_gl_internal.h"
#include "backend_gl.h"
#include "rainfall/render/common/shader_gen_common.h"
#include "rainfall/heap_diag.h"
#include "rainfall/log.h"
#include "rainfall/dev/tweaker.h"
#include "rainfall/dev/stats.h"

#include <glad/glad.h>

#include <algorithm>
#include <math.h>
#include <mutex>
#include <thread>
#include <stdio.h>
#include <string.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <stddef.h>
#include <vector>

#include "rainfall/platform.h"
#ifdef _WIN32
#include <direct.h>
#define RF_GL_MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define RF_GL_MKDIR(p) mkdir((p), 0777)
#endif

struct RFGLPipeline {
    GLuint program;
    GLint  samplerUniformLoc[8];
    GLenum cullFace;
    bool   cullEnabled;
    bool   depthTestEnabled;
    bool   depthWriteEnabled;
    GLenum depthFunc;
    bool   blendEnabled;
    GLenum blendSrcColor;
    GLenum blendDstColor;
    GLenum blendOpColor;
    GLenum blendSrcAlpha;
    GLenum blendDstAlpha;
    GLenum blendOpAlpha;
    bool   writeR, writeG, writeB, writeA;
    GLenum primitiveType;
};

static constexpr GLuint kBindDrawUniforms  = 0;
static constexpr GLuint kBindStateUniforms = 1;
static constexpr GLuint kBindBoneUniforms  = 2;
static constexpr GLuint kBindFSUniforms    = 3;
static constexpr GLuint kBindFSPaletteUniforms = 4;
static constexpr GLuint kBindSceneDepthTexture = 8;
static constexpr GLuint kBindBgCopyTexture = 9;

static GLuint s_bootstrapProgram             = 0;
static RFGLPipeline* s_bootstrapPipelineTriList   = nullptr;
static RFGLPipeline* s_bootstrapPipelineTriStrip  = nullptr;
static RFGLPipeline* s_bootstrapPipelineLineList  = nullptr;
static RFGLPipeline* s_bootstrapPipelineLineStrip = nullptr;
static RFGLPipeline* s_bootstrapPipelinePoints    = nullptr;

extern "C" void rfGPUSwitchPipelineCacheGL(u64 newSourceHash) {
    g_rfPipelineCache.switchCache(newSourceHash);
}

static std::unordered_map<u64, GLuint, std::hash<u64>, std::equal_to<u64>,
                          RFHostAllocator<std::pair<const u64, GLuint> > >
    s_samplerCache;
static std::mutex                           s_samplerCacheMutex;

static bool s_instancingEnabled = true;

struct RFGLStateCache {
    bool initialized;
    GLuint program;
    bool cullEnabled;
    GLenum cullFace;
    bool depthTestEnabled;
    GLenum depthFunc;
    bool depthWriteEnabled;
    bool blendEnabled;
    GLenum blendSrcColor;
    GLenum blendDstColor;
    GLenum blendSrcAlpha;
    GLenum blendDstAlpha;
    GLenum blendOpColor;
    GLenum blendOpAlpha;
    bool writeR, writeG, writeB, writeA;
    GLenum polygonMode;
};

static RFGLStateCache s_stateCache = {};

struct RFGLUniformStream {
    GLuint buffer = 0;
    GLuint buffers[4] = {};
    GLsync fences[4] = {};
    u32 bufferIdx = 0;
    u8* mapped = nullptr;
    u8* cpuShadow = nullptr;
    u32 capacity = 0;
    u32 cursor = 0;
    bool persistent = false;
    bool coherent = false;
};

static RFGLUniformStream s_drawUniformStream = {};
static RFGLUniformStream s_drawInstStream = {};
static RFGLUniformStream s_stateUniformStream = {};
static RFGLUniformStream s_boneUniformStream = {};
static RFGLUniformStream s_fragUniformStream = {};
static RFGLUniformStream s_fragPaletteUniformStream = {};
static std::vector<u32, RFHostAllocator<u32> > s_prepDrawRangeOff;
static std::vector<u32, RFHostAllocator<u32> > s_prepStateRangeOff;
static std::vector<u32, RFHostAllocator<u32> > s_prepBoneRangeOff;
static std::vector<u32, RFHostAllocator<u32> > s_prepFragRangeOff;
static std::vector<u32, RFHostAllocator<u32> > s_prepFragPaletteRangeOff;
static bool s_uniformStreamsPrepared = false;
static GLuint s_lastBoundDrawVao = 0;
static u32 s_uniformBufferOffsetAlign = 256u;

static RFGPUTexBinding s_flushTexBindings[8] = {};
static u8 s_flushNumTexBindings = 0;
static u32 s_flushTexBindingsOffset = RF_GPU_TEXBINDINGS_OFFSET_NONE;
static bool s_flushTexCacheValid = false;
static GLuint s_flushBoundTextures[8] = {};
static u64 s_flushBoundSamplers[8] = {};
static int s_flushCurrentTextureUnit = -1;

static GLuint s_whiteTexture   = 0;
static GLuint s_defaultSampler = 0;
static GLuint s_blackTexture   = 0;
static GLuint s_bgCopySampler  = 0;

void rfGLSetInstancingAllowed(bool isAllowed) {
    s_instancingEnabled = isAllowed;
}

static inline u32 rfGLAlignUpU32(u32 value, u32 alignment) {
    return (value + alignment - 1u) & ~(alignment - 1u);
}

static void rfGLInvalidateCachedDrawStateInternal() {
    s_stateCache = {};
    s_lastBoundDrawVao = 0;
}

extern "C" void rfGLInvalidateCachedDrawState(void) {
    rfGLInvalidateCachedDrawStateInternal();
    s_flushTexCacheValid = false;
}

extern "C" void rfGLInvalidateFlushTextureCache(void) {
    s_flushTexCacheValid = false;
}

extern "C" void rfGLInvalidateRasterStateAfterPass(void) {
    if (s_stateCache.initialized)
        s_stateCache.program = 0;
}

static void rfGLWaitAndDeleteFence(GLsync* fence) {
    if (!fence || !*fence) return;
    // Try non-blocking first, if already signaled we avoid any sleep at all
    GLenum waitResult = glClientWaitSync(*fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
    while (waitResult == GL_TIMEOUT_EXPIRED) {
        std::this_thread::yield();
        waitResult = glClientWaitSync(*fence, GL_SYNC_FLUSH_COMMANDS_BIT, 500000ULL);
    }
    glDeleteSync(*fence);
    *fence = nullptr;
}

static bool rfGLInitUniformStream(RFGLUniformStream* stream, u32 minCapacityBytes) {
    if (!stream) return false;
    if (stream->buffer) return true;

    glGenBuffers(1, &stream->buffer);
    if (!stream->buffer) return false;

    stream->capacity = rfGLAlignUpU32(minCapacityBytes, s_uniformBufferOffsetAlign);
    glBindBuffer(GL_UNIFORM_BUFFER, stream->buffer);

    if (GLAD_GL_ARB_buffer_storage) {
        const GLbitfield storageFlags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
        glBufferStorage(GL_UNIFORM_BUFFER, stream->capacity, nullptr, storageFlags);
        const GLbitfield mapFlags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
        stream->mapped = static_cast<u8*>(glMapBufferRange(GL_UNIFORM_BUFFER, 0, stream->capacity, mapFlags));
        if (stream->mapped) {
            stream->persistent = true;
            stream->coherent = true;
        } else {
            glDeleteBuffers(1, &stream->buffer);
            glGenBuffers(4, stream->buffers);
            for (int i = 0; i < 4; i++) {
                glBindBuffer(GL_UNIFORM_BUFFER, stream->buffers[i]);
                glBufferData(GL_UNIFORM_BUFFER, stream->capacity, nullptr, GL_STREAM_DRAW);
                stream->fences[i] = nullptr;
            }
            stream->cpuShadow = static_cast<u8*>(malloc(stream->capacity));
            stream->bufferIdx = 0;
            stream->buffer = stream->buffers[0];
        }
    } else {
        glDeleteBuffers(1, &stream->buffer);
        glGenBuffers(4, stream->buffers);
        for (int i = 0; i < 4; i++) {
            glBindBuffer(GL_UNIFORM_BUFFER, stream->buffers[i]);
            glBufferData(GL_UNIFORM_BUFFER, stream->capacity, nullptr, GL_STREAM_DRAW);
            stream->fences[i] = nullptr;
        }
        stream->cpuShadow = static_cast<u8*>(malloc(stream->capacity));
        stream->bufferIdx = 0;
        stream->buffer = stream->buffers[0];
    }

    stream->cursor = 0;
    return true;
}

static void rfGLStreamNextBuffer(RFGLUniformStream* stream) {
    if (!stream->persistent && stream->cpuShadow && stream->cursor > 0) {
        glBindBuffer(GL_UNIFORM_BUFFER, stream->buffer);
        glBufferSubData(GL_UNIFORM_BUFFER, 0, (GLsizeiptr)stream->cursor, stream->cpuShadow);
    }

    stream->bufferIdx = (stream->bufferIdx + 1) % 4;
    stream->buffer = stream->buffers[stream->bufferIdx];

    rfGLWaitAndDeleteFence(&stream->fences[stream->bufferIdx]);
}

static void rfGLShutdownUniformStream(RFGLUniformStream* stream) {
    if (!stream || !stream->buffer) return;
    for (int i = 0; i < 4; i++) {
        rfGLWaitAndDeleteFence(&stream->fences[i]);
    }
    glBindBuffer(GL_UNIFORM_BUFFER, stream->buffer);
    if (stream->persistent && stream->mapped) {
        glUnmapBuffer(GL_UNIFORM_BUFFER);
        glDeleteBuffers(1, &stream->buffer);
    } else {
        glDeleteBuffers(4, stream->buffers);
    }
    if (stream->cpuShadow) {
        free(stream->cpuShadow);
        stream->cpuShadow = nullptr;
    }
    *stream = {};
}

static void rfGLBeginUniformStreamUpload(RFGLUniformStream* stream) {
    if (!stream || !stream->buffer)
        return;

    if (stream->persistent) {
        rfGLWaitAndDeleteFence(&stream->fences[0]);
    } else {
        rfGLStreamNextBuffer(stream);
    }
    stream->cursor = 0;
}

static void rfGLEndUniformStreamUpload(RFGLUniformStream* stream) {
    if (!stream || !stream->buffer)
        return;

    if (!stream->persistent && stream->cpuShadow && stream->cursor > 0) {
        glBindBuffer(GL_UNIFORM_BUFFER, stream->buffer);
        glBufferSubData(GL_UNIFORM_BUFFER, 0, (GLsizeiptr)stream->cursor, stream->cpuShadow);
    }
}

static void rfGLReplaceStreamFence(RFGLUniformStream* stream) {
    if (!stream)
        return;
    const u32 slot = stream->persistent ? 0 : stream->bufferIdx;
    if (stream->fences[slot])
        glDeleteSync(stream->fences[slot]);
    stream->fences[slot] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
}

static u32 rfGLStreamUpload(RFGLUniformStream* stream, const void* data, u32 size, u32 alignment) {
    if (!stream || !stream->buffer || !data || size == 0)
        return 0;

    u32 offset = rfGLAlignUpU32(stream->cursor, alignment);
    if (offset + size > stream->capacity) {
        if (stream->persistent) {
            rfGLWaitAndDeleteFence(&stream->fences[0]);
        } else {
            rfGLStreamNextBuffer(stream);
        }
        offset = 0;
        stream->cursor = 0;
    }

    if (stream->persistent && stream->mapped) {
        memcpy(stream->mapped + offset, data, size);
    } else if (stream->cpuShadow) {
        memcpy(stream->cpuShadow + offset, data, size);
    } else {
        glBindBuffer(GL_UNIFORM_BUFFER, stream->buffer);
        glBufferSubData(GL_UNIFORM_BUFFER, (GLintptr)offset, (GLsizeiptr)size, data);
    }

    stream->cursor = offset + size;
    return offset;
}

static GLuint rfGLUploadInstancedDrawUniforms(const void* data, u32 size, u32* outOffset) {
    if (s_drawUniformStream.persistent || !s_drawInstStream.buffer) {
        *outOffset = rfGLStreamUpload(&s_drawUniformStream, data, size, s_uniformBufferOffsetAlign);
        return s_drawUniformStream.buffer;
    }
    *outOffset = rfGLStreamUpload(&s_drawInstStream, data, size, s_uniformBufferOffsetAlign);
    return s_drawInstStream.buffer;
}

static GLuint rfGLTextureCreateInternal(u16 width, u16 height,
                                        const u8* rgbaData, int numLevels);
static void rfGLTextureFlushUploadsInternal(void);

extern "C" bool rfGLShaderGetOrCreate(u64 hash, const RFShaderConfig* config,
                                       GLuint* outVS, GLuint* outFS,
                                       u32* outNumSamplers);


static void rfGLSetupVertexAttribPointers(u32 baseOffset) {
    struct FloatA { GLuint loc; GLint size; GLenum type; GLboolean norm; GLuint offset; };
    static const FloatA floatAttribs[] = {
        { RF_GPU_ATTR_POSITION, 3, GL_FLOAT,         GL_FALSE,  0  },
        { RF_GPU_ATTR_NORMAL,   3, GL_FLOAT,         GL_FALSE,  12 },
        { RF_GPU_ATTR_COLOR0,   4, GL_UNSIGNED_BYTE, GL_TRUE,   24 },
        { RF_GPU_ATTR_COLOR1,   4, GL_UNSIGNED_BYTE, GL_TRUE,   28 },
        { RF_GPU_ATTR_TEX0,     2, GL_FLOAT,         GL_FALSE,  32 },
        { RF_GPU_ATTR_TEX1,     2, GL_FLOAT,         GL_FALSE,  40 },
        { RF_GPU_ATTR_TEX3,     2, GL_FLOAT,         GL_FALSE,  52 },
    };
    for (const auto& a : floatAttribs) {
        glEnableVertexAttribArray(a.loc);
        glVertexAttribPointer(a.loc, a.size, a.type, a.norm,
                              RF_GPU_FIXED_VERTEX_STRIDE,
                              (const void*)(uintptr_t)(baseOffset + a.offset));
    }
    glEnableVertexAttribArray(RF_GPU_ATTR_TEX2);
    glVertexAttribIPointer(RF_GPU_ATTR_TEX2, 1, GL_UNSIGNED_INT,
                           RF_GPU_FIXED_VERTEX_STRIDE,
                           (const void*)(uintptr_t)(baseOffset + 48));
}

extern "C" void rfGLBackendSetupVertexAttribs(void) {
    rfGLSetupVertexAttribPointers(0);
}

static const char* rfGLShaderStageName(GLenum type) {
    switch (type) {
        case GL_VERTEX_SHADER:   return "vertex";
        case GL_FRAGMENT_SHADER: return "fragment";
        case GL_GEOMETRY_SHADER: return "geometry";
        default:                 return "unknown";
    }
}

static GLuint compileShader(GLenum type, const char* source) {
    if (!source || !source[0]) {
        RF_ERROR("gl", "shader compile error: empty %s shader source",
                 rfGLShaderStageName(type));
        return 0;
    }

    GLuint shader = glCreateShader(type);
    if (!shader) {
        RF_ERROR("gl", "shader compile error: glCreateShader failed for %s shader (GL error 0x%x)",
                 rfGLShaderStageName(type), (unsigned)glGetError());
        return 0;
    }

    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint logLen = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLen);
        std::vector<char> log((size_t)(logLen > 0 ? logLen + 1 : 4096), '\0');
        GLsizei written = 0;
        glGetShaderInfoLog(shader, (GLsizei)log.size(), &written, log.data());
        RF_ERROR("gl", "%s shader compile error (logLen=%d):\n%s",
                 rfGLShaderStageName(type), (int)logLen, log.data());
        if (written <= 0) {
            RF_ERROR("gl", "first lines of %s shader source:\n%.512s",
                     rfGLShaderStageName(type), source);
        }
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static void bindProgramUniformBlocks(GLuint prog) {
    GLuint idx;
    idx = glGetUniformBlockIndex(prog, "DrawUniforms");
    if (idx != GL_INVALID_INDEX) glUniformBlockBinding(prog, idx, kBindDrawUniforms);
    idx = glGetUniformBlockIndex(prog, "StateUniforms");
    if (idx != GL_INVALID_INDEX) glUniformBlockBinding(prog, idx, kBindStateUniforms);
    idx = glGetUniformBlockIndex(prog, "BoneUniforms");
    if (idx != GL_INVALID_INDEX) glUniformBlockBinding(prog, idx, kBindBoneUniforms);
    idx = glGetUniformBlockIndex(prog, "FSUniforms");
    if (idx != GL_INVALID_INDEX) glUniformBlockBinding(prog, idx, kBindFSUniforms);
    idx = glGetUniformBlockIndex(prog, "FSPaletteUniforms");
    if (idx != GL_INVALID_INDEX) glUniformBlockBinding(prog, idx, kBindFSPaletteUniforms);
}

static GLuint linkProgram(GLuint vs, GLuint fs) {
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        RF_ERROR("gl", "program link error:\n%s", log);
        glDeleteProgram(prog);
        return 0;
    }
    bindProgramUniformBlocks(prog);
    return prog;
}

static void rfGLInitializeSamplerUniforms(RFGLPipeline* pipeline) {
    if (!pipeline || !pipeline->program) return;

    glUseProgram(pipeline->program);
    for (int t = 0; t < 8; t++) {
        char uname[16];
        snprintf(uname, sizeof(uname), "tex%d", t);
        pipeline->samplerUniformLoc[t] = glGetUniformLocation(pipeline->program, uname);
        if (pipeline->samplerUniformLoc[t] >= 0) {
            glUniform1i(pipeline->samplerUniformLoc[t], t);
        }
    }
    GLint sceneDepthLoc = glGetUniformLocation(pipeline->program, "rfSceneDepth");
    if (sceneDepthLoc >= 0) glUniform1i(sceneDepthLoc, (GLint)kBindSceneDepthTexture);
    GLint bgCopyLoc = glGetUniformLocation(pipeline->program, "rfBgCopy");
    if (bgCopyLoc >= 0) glUniform1i(bgCopyLoc, (GLint)kBindBgCopyTexture);
    glUseProgram(0);
}

extern "C" GLuint rfGLCompileProgramFromSources(const char* vsSrc, const char* fsSrc) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc);
    if (!vs) return 0;
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);
    if (!fs) { glDeleteShader(vs); return 0; }
    GLuint prog = linkProgram(vs, fs);
    glDeleteShader(vs);
    glDeleteShader(fs);
    return prog;
}

extern "C" GLuint rfGLCompileShaderStage(GLenum type, const char* src) {
    return compileShader(type, src);
}

static GLenum gxToGLBlendFactor(u8 gxFactor, bool isSrcFactor) {
    switch (rfGxResolveBlendFactor(gxFactor, isSrcFactor ? 1 : 0)) {
        case RF_GPU_BLEND_ZERO: return GL_ZERO;
        case RF_GPU_BLEND_ONE: return GL_ONE;
        case RF_GPU_BLEND_SRC_COLOR: return GL_SRC_COLOR;
        case RF_GPU_BLEND_INV_SRC_COLOR: return GL_ONE_MINUS_SRC_COLOR;
        case RF_GPU_BLEND_DST_COLOR: return GL_DST_COLOR;
        case RF_GPU_BLEND_INV_DST_COLOR: return GL_ONE_MINUS_DST_COLOR;
        case RF_GPU_BLEND_SRC_ALPHA: return GL_SRC_ALPHA;
        case RF_GPU_BLEND_INV_SRC_ALPHA: return GL_ONE_MINUS_SRC_ALPHA;
        case RF_GPU_BLEND_DST_ALPHA: return GL_DST_ALPHA;
        case RF_GPU_BLEND_INV_DST_ALPHA: return GL_ONE_MINUS_DST_ALPHA;
        default: return GL_ONE;
    }
}

static GLenum gxToGLCompareOp(u8 gxFunc) {
    if (rfGLReversedDepthActive()) {
        switch (rfGxResolveCompareOp(gxFunc)) {
            case RF_GPU_COMPARE_NEVER: return GL_NEVER;
            case RF_GPU_COMPARE_LESS: return GL_GREATER;
            case RF_GPU_COMPARE_EQUAL: return GL_EQUAL;
            case RF_GPU_COMPARE_LEQUAL: return GL_GEQUAL;
            case RF_GPU_COMPARE_GREATER: return GL_LESS;
            case RF_GPU_COMPARE_NEQUAL: return GL_NOTEQUAL;
            case RF_GPU_COMPARE_GEQUAL: return GL_LEQUAL;
            case RF_GPU_COMPARE_ALWAYS: return GL_ALWAYS;
            default: return GL_GEQUAL;
        }
    }
    switch (rfGxResolveCompareOp(gxFunc)) {
        case RF_GPU_COMPARE_NEVER: return GL_NEVER;
        case RF_GPU_COMPARE_LESS: return GL_LESS;
        case RF_GPU_COMPARE_EQUAL: return GL_EQUAL;
        case RF_GPU_COMPARE_LEQUAL: return GL_LEQUAL;
        case RF_GPU_COMPARE_GREATER: return GL_GREATER;
        case RF_GPU_COMPARE_NEQUAL: return GL_NOTEQUAL;
        case RF_GPU_COMPARE_GEQUAL: return GL_GEQUAL;
        case RF_GPU_COMPARE_ALWAYS: return GL_ALWAYS;
        default: return GL_LEQUAL;
    }
}

static GLenum gxToGLCullFace(u8 gxCull, bool& outEnabled) {
    RFGxCullState c = rfGxResolveCull(gxCull);
    outEnabled = c.enabled != 0;
    return c.cullFront ? GL_CCW : GL_CW;
}

static GLenum gxToGLWrap(u8 gxWrap) {
    switch (rfGxResolveWrap(gxWrap)) {
        case RF_GPU_WRAP_CLAMP: return GL_CLAMP_TO_EDGE;
        case RF_GPU_WRAP_REPEAT: return GL_REPEAT;
        case RF_GPU_WRAP_MIRROR: return GL_MIRRORED_REPEAT;
        default: return GL_REPEAT;
    }
}

static GLenum gxToGLFilter(u8 gxFilter) {
    return rfGxFilterIsNearest(gxFilter) ? GL_NEAREST : GL_LINEAR;
}

static GLenum gxPrimToGL(u8 primType) {
    switch (rfGxResolvePrim(primType)) {
        case RF_GPU_PRIM_TRIANGLES: return GL_TRIANGLES;
        case RF_GPU_PRIM_TRISTRIP: return GL_TRIANGLE_STRIP;
        case RF_GPU_PRIM_LINES: return GL_LINES;
        case RF_GPU_PRIM_LINESTRIP: return GL_LINE_STRIP;
        case RF_GPU_PRIM_POINTS: return GL_POINTS;
        default: return GL_TRIANGLES;
    }
}

static RFGLPipeline* createPipelineWithState(GLuint program, GLenum primType,
                                              const RFGPURenderState* state) {
    RFGLPipeline* p = new RFGLPipeline();
    memset(p, 0, sizeof(*p));
    p->program       = program;
    p->primitiveType = primType;
    for (int i = 0; i < 8; i++) p->samplerUniformLoc[i] = -2;

    if (state) {
        p->cullFace = gxToGLCullFace(state->cullMode, p->cullEnabled);
    } else {
        p->cullEnabled = false;
        p->cullFace    = GL_CW;
    }
    if (primType != GL_TRIANGLES && primType != GL_TRIANGLE_STRIP) {
        p->cullEnabled = false;
        p->cullFace = GL_CW;
    }

    if (state && state->depthTest) {
        p->depthTestEnabled  = true;
        p->depthWriteEnabled = (state->depthWrite != 0);
        p->depthFunc         = gxToGLCompareOp(state->depthFunc);
    } else {
        p->depthTestEnabled  = false;
        p->depthWriteEnabled = false;
        p->depthFunc         = GL_ALWAYS;
    }

    p->blendOpColor = GL_FUNC_ADD;
    p->blendOpAlpha = GL_FUNC_ADD;

    if (state) {
        switch (state->blendMode) {
            case 1:
                p->blendEnabled  = true;
                p->blendSrcColor = gxToGLBlendFactor(state->srcFactor, true);
                p->blendDstColor = gxToGLBlendFactor(state->dstFactor, false);
                p->blendSrcAlpha = p->blendSrcColor;
                p->blendDstAlpha = p->blendDstColor;
                break;
            case 2: {
                p->blendEnabled = true;
                switch (state->logicOp) {
                    case 0:  p->blendSrcColor = GL_ZERO;                 p->blendDstColor = GL_ZERO; break;
                    case 1:  p->blendSrcColor = GL_DST_COLOR;            p->blendDstColor = GL_ZERO; break;
                    case 3:  p->blendSrcColor = GL_ONE;                  p->blendDstColor = GL_ZERO; break;
                    case 4:  p->blendSrcColor = GL_ZERO;                 p->blendDstColor = GL_ONE;  break;
                    case 5:  p->blendSrcColor = GL_ONE_MINUS_DST_COLOR;  p->blendDstColor = GL_ZERO; break;
                    case 7:  p->blendSrcColor = GL_ONE;                  p->blendDstColor = GL_ONE;  break;
                    case 15:
                    default: p->blendSrcColor = GL_ONE;                  p->blendDstColor = GL_ZERO; break;
                }
                p->blendSrcAlpha = p->blendSrcColor;
                p->blendDstAlpha = p->blendDstColor;
                break;
            }
            case 3:
                p->blendEnabled  = true;
                p->blendSrcColor = GL_ONE;  p->blendDstColor = GL_ONE;
                p->blendOpColor  = GL_FUNC_REVERSE_SUBTRACT;
                p->blendSrcAlpha = GL_ONE;  p->blendDstAlpha = GL_ONE;
                p->blendOpAlpha  = GL_FUNC_REVERSE_SUBTRACT;
                break;
            default:
                p->blendEnabled  = false;
                p->blendSrcColor = GL_ONE;  p->blendDstColor = GL_ZERO;
                p->blendSrcAlpha = GL_ONE;  p->blendDstAlpha = GL_ZERO;
                break;
        }
        if (state->dstAlphaEnabled && p->blendEnabled) {
            p->blendSrcAlpha = GL_ONE;
            p->blendDstAlpha = GL_ZERO;
            p->blendOpAlpha  = GL_FUNC_ADD;
        }
        p->writeR = p->writeG = p->writeB = (state->colorWrite != 0);
        p->writeA = (state->alphaWrite != 0);
    } else {
        p->blendEnabled  = true;
        p->blendSrcColor = GL_SRC_ALPHA;
        p->blendDstColor = GL_ONE_MINUS_SRC_ALPHA;
        p->blendSrcAlpha = GL_ONE;
        p->blendDstAlpha = GL_ONE_MINUS_SRC_ALPHA;
        p->writeR = p->writeG = p->writeB = p->writeA = true;
    }

    return p;
}

static void applyRenderState(const RFGLPipeline* p) {
    if (!s_stateCache.initialized) {
        glCullFace(GL_BACK);
        glFrontFace(GL_CW);
        s_stateCache.initialized = true;
        s_stateCache.program = 0;
        s_stateCache.cullEnabled = !p->cullEnabled;
        s_stateCache.depthTestEnabled = !p->depthTestEnabled;
        s_stateCache.depthWriteEnabled = !p->depthWriteEnabled;
        s_stateCache.blendEnabled = !p->blendEnabled;
        s_stateCache.writeR = !p->writeR;
        s_stateCache.writeG = !p->writeG;
        s_stateCache.writeB = !p->writeB;
        s_stateCache.writeA = !p->writeA;
        s_stateCache.cullFace = 0;
        s_stateCache.depthFunc = 0;
        s_stateCache.blendSrcColor = 0;
        s_stateCache.blendDstColor = 0;
        s_stateCache.blendSrcAlpha = 0;
        s_stateCache.blendDstAlpha = 0;
        s_stateCache.blendOpColor = 0;
        s_stateCache.blendOpAlpha = 0;
        s_stateCache.polygonMode = 0;
    }

    if (s_stateCache.program != p->program) {
        glUseProgram(p->program);
        s_stateCache.program = p->program;
    }

    if (s_stateCache.cullEnabled != p->cullEnabled) {
        (p->cullEnabled ? glEnable : glDisable)(GL_CULL_FACE);
        s_stateCache.cullEnabled = p->cullEnabled;
    }
    if (p->cullEnabled && s_stateCache.cullFace != p->cullFace) {
        glFrontFace(p->cullFace);
        s_stateCache.cullFace = p->cullFace;
    }

    if (s_stateCache.depthTestEnabled != p->depthTestEnabled) {
        (p->depthTestEnabled ? glEnable : glDisable)(GL_DEPTH_TEST);
        s_stateCache.depthTestEnabled = p->depthTestEnabled;
    }
    if (p->depthTestEnabled && s_stateCache.depthFunc != p->depthFunc) {
        glDepthFunc(p->depthFunc);
        s_stateCache.depthFunc = p->depthFunc;
    }
    if (s_stateCache.depthWriteEnabled != p->depthWriteEnabled) {
        glDepthMask(p->depthWriteEnabled ? GL_TRUE : GL_FALSE);
        s_stateCache.depthWriteEnabled = p->depthWriteEnabled;
    }

    if (s_stateCache.blendEnabled != p->blendEnabled) {
        (p->blendEnabled ? glEnable : glDisable)(GL_BLEND);
        s_stateCache.blendEnabled = p->blendEnabled;
    }
    if (s_stateCache.blendSrcColor != p->blendSrcColor ||
        s_stateCache.blendDstColor != p->blendDstColor ||
        s_stateCache.blendSrcAlpha != p->blendSrcAlpha ||
        s_stateCache.blendDstAlpha != p->blendDstAlpha) {
        glBlendFuncSeparate(p->blendSrcColor, p->blendDstColor,
                            p->blendSrcAlpha, p->blendDstAlpha);
        s_stateCache.blendSrcColor = p->blendSrcColor;
        s_stateCache.blendDstColor = p->blendDstColor;
        s_stateCache.blendSrcAlpha = p->blendSrcAlpha;
        s_stateCache.blendDstAlpha = p->blendDstAlpha;
    }
    if (s_stateCache.blendOpColor != p->blendOpColor ||
        s_stateCache.blendOpAlpha != p->blendOpAlpha) {
        glBlendEquationSeparate(p->blendOpColor, p->blendOpAlpha);
        s_stateCache.blendOpColor = p->blendOpColor;
        s_stateCache.blendOpAlpha = p->blendOpAlpha;
    }

    if (s_stateCache.writeR != p->writeR || s_stateCache.writeG != p->writeG ||
        s_stateCache.writeB != p->writeB || s_stateCache.writeA != p->writeA) {
        glColorMask(p->writeR ? GL_TRUE : GL_FALSE,
                    p->writeG ? GL_TRUE : GL_FALSE,
                    p->writeB ? GL_TRUE : GL_FALSE,
                    p->writeA ? GL_TRUE : GL_FALSE);
        s_stateCache.writeR = p->writeR;
        s_stateCache.writeG = p->writeG;
        s_stateCache.writeB = p->writeB;
        s_stateCache.writeA = p->writeA;
    }

    GLenum polygonMode = GL_FILL;
#if RAINFALL_DEV_MODE
    {
        RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
        if (ov && ov->forceWireframe)
            polygonMode = GL_LINE;
    }
#endif
    if (s_stateCache.polygonMode != polygonMode) {
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
        s_stateCache.polygonMode = polygonMode;
    }
}

#define RF_GL_PIPELINE_CACHE_MAGIC 0x52464350u

#pragma pack(push, 1)
struct RFGLPipelineCacheEntry {
    u64 pipelineKey;
    u64 shaderHash;
    u8  primType;
    u8  _pad[3];
    RFGPURenderState renderState;
    RFShaderConfig   config;
};
#pragma pack(pop)

static char s_shaderCacheDir[512] = {};
static std::unordered_set<u64, std::hash<u64>, std::equal_to<u64>, RFHostAllocator<u64> >
    s_savedPipelineKeys;

static float s_gameBaseW = 640.0f;
static float s_gameBaseH = 480.0f;

void rfGLPipelineSetGameBase(float w, float h) {
    s_gameBaseW = w > 0 ? w : 640.0f;
    s_gameBaseH = h > 0 ? h : 480.0f;
}

void rfGLPipelineSetShaderCacheDir(const char* dir) {
    if (!dir || !dir[0]) {
        s_shaderCacheDir[0] = '\0';
        return;
    }
    snprintf(s_shaderCacheDir, sizeof(s_shaderCacheDir), "%s", dir);
    RF_GL_MKDIR(s_shaderCacheDir);
}

static void rfGLInitShaderCacheDir() {
    if (s_shaderCacheDir[0])
        return;

    const char* pref = rfPlatformGetPrefPath("Linifadomra", "CourageReborn");
    if (!pref || !pref[0])
        return;

    snprintf(s_shaderCacheDir, sizeof(s_shaderCacheDir), "%sshader_cache", pref);
    RF_GL_MKDIR(s_shaderCacheDir);
    rfPlatformFree(pref);
}

static void rfGLBuildPipelineCachePath(char* out, size_t outSize) {
    rfGLInitShaderCacheDir();
    if (!s_shaderCacheDir[0]) {
        if (outSize) out[0] = '\0';
        return;
    }
    snprintf(out, outSize, "%s/pipeline_cache_v%u.bin",
             s_shaderCacheDir, (u32)RF_PIPELINE_CACHE_VERSION);
}

static void rfGLShaderCacheRecordPipeline(u64 pipelineKey, u64 shaderHash,
                                          const RFShaderConfig* config,
                                          u8 primType,
                                          const RFGPURenderState* renderState) {
    if (!config || !renderState)
        return;
    if (s_savedPipelineKeys.count(pipelineKey))
        return;
    s_savedPipelineKeys.insert(pipelineKey);

    char path[600];
    rfGLBuildPipelineCachePath(path, sizeof(path));
    if (!path[0])
        return;

    RFGLPipelineCacheEntry entry = {};
    entry.pipelineKey = pipelineKey;
    entry.shaderHash = shaderHash;
    entry.primType = primType;
    entry.renderState = *renderState;
    entry.config = *config;

    rfCacheLogAppend(path, RF_GL_PIPELINE_CACHE_MAGIC, (u32)sizeof(RFGLPipelineCacheEntry),
                     &entry);
}

static void rfGLPipelinePrecompileFromDisk();

u64 RFBackendGL::hashPipelineKey(u64 shaderHash, u8 primType,
                                    const RFGPURenderState* state) {
    return RFPipelineCache::hashKey(shaderHash, primType, state);
}

static void* pipelineCacheCreate(u64 shaderHash, u8 primType, const RFGPURenderState* state,
                                 const RFShaderConfig* shaderConfig) {
    GLuint vsID = 0, fsID = 0;
    if (!rfGLShaderGetOrCreate(shaderHash, shaderConfig, &vsID, &fsID, nullptr))
        return nullptr;

    GLuint prog = linkProgram(vsID, fsID);
    if (!prog) return nullptr;

    GLenum glPrim = gxPrimToGL(primType);
    RFGLPipeline* pipeline = createPipelineWithState(prog, glPrim, state);
    if (pipeline) {
        rfGLInitializeSamplerUniforms(pipeline);
        if (shaderConfig && state) {
            u64 key = RFPipelineCache::hashKey(shaderHash, primType, state);
            rfGLShaderCacheRecordPipeline(key, shaderHash, shaderConfig, primType, state);
        }
    }
    return pipeline;
}

static void pipelineCacheDestroy(void* pipeline) {
    RFGLPipeline* p = (RFGLPipeline*)pipeline;
    if (p) {
        if (p->program) glDeleteProgram(p->program);
        delete p;
    }
}

static RFGLPipeline* getOrCreatePipeline(u64 shaderHash, u8 primType,
                                          const RFGPURenderState* state,
                                          const RFShaderConfig* shaderConfig) {
    return (RFGLPipeline*)g_rfPipelineCache.getOrCreate(shaderHash, primType, state, shaderConfig);
}

struct RFGLPipelineCacheLoadCtx {
    std::unordered_set<u64> seen;
    u32 unique;
};

static void rfGLPipelineCacheLoadRecord(const void* record, void* user) {
    RFGLPipelineCacheEntry entry;
    memcpy(&entry, record, sizeof(entry));

    if (entry.config.numTevStages == 0 || entry.config.numTevStages > RF_SHADER_MAX_TEV_STAGES ||
        entry.config.numTexGens > RF_SHADER_MAX_TEX_COORDS ||
        entry.config.numIndStages > 4 || entry.config.numColorChans > 4 || entry.primType > 4)
        return;
    for (int i = 0; i < entry.config.numTevStages; i++) {
        if (entry.config.tevStages[i].rasSwapSel > 3 || entry.config.tevStages[i].texSwapSel > 3)
            return;
    }

    RFGLPipelineCacheLoadCtx* ctx = (RFGLPipelineCacheLoadCtx*)user;
    if (!ctx->seen.insert(entry.pipelineKey).second)
        return;
    s_savedPipelineKeys.insert(entry.pipelineKey);
    getOrCreatePipeline(entry.shaderHash, entry.primType, &entry.renderState, &entry.config);
    ctx->unique++;
}

static void rfGLPipelinePrecompileFromDisk() {
    char path[600];
    rfGLBuildPipelineCachePath(path, sizeof(path));
    if (!path[0])
        return;

    RFGLPipelineCacheLoadCtx ctx;
    ctx.seen.reserve(256);
    ctx.unique = 0;

    rfCacheLogLoad(path, RF_GL_PIPELINE_CACHE_MAGIC, (u32)sizeof(RFGLPipelineCacheEntry),
                   rfGLPipelineCacheLoadRecord, &ctx);

    if (ctx.unique > 0) {
        RF_INFO("gl", "precompiled %u pipeline%s from disk cache",
                 ctx.unique, ctx.unique == 1 ? "" : "s");
    }
}

static RFGLPipeline* getBootstrapPipeline(u8 primType) {
    switch (primType) {
        case 0: return s_bootstrapPipelineTriList;
        case 1: return s_bootstrapPipelineTriStrip;
        case 2: return s_bootstrapPipelineLineList;
        case 3: return s_bootstrapPipelineLineStrip;
        case 4: return s_bootstrapPipelinePoints;
        default: return s_bootstrapPipelineTriList;
    }
}

static u64 rfGLSamplerGetOrCreateInternal(u8 wrapS, u8 wrapT,
                                          u8 minFilter, u8 magFilter,
                                          f32 minLOD, f32 maxLOD,
                                          f32 lodBias, u8 maxAniso) {
    u64 key = rfSamplerCachePackKey(wrapS, wrapT, minFilter, magFilter, minLOD, maxLOD, &lodBias,
                                    maxAniso, RF_SAMPLER_BIAS_FLOAT_BITS);
    {
        std::lock_guard<std::mutex> cacheLock(s_samplerCacheMutex);
        auto it = s_samplerCache.find(key);
        if (it != s_samplerCache.end()) return it->second;
    }

    bool wantsMips = (minFilter >= 2);

    GLuint sampler = 0;
    glGenSamplers(1, &sampler);
    if (!sampler) return 0;

    glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, gxToGLWrap(wrapS));
    glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, gxToGLWrap(wrapT));
    glSamplerParameteri(sampler, GL_TEXTURE_WRAP_R, GL_REPEAT);
    glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, gxToGLFilter(magFilter));

    if (wantsMips) {
        GLenum minF = GL_LINEAR_MIPMAP_LINEAR;
        switch (minFilter) {
            case 2: minF = GL_NEAREST_MIPMAP_NEAREST; break;
            case 3: minF = GL_LINEAR_MIPMAP_NEAREST;  break;
            case 4: minF = GL_NEAREST_MIPMAP_LINEAR;  break;
            case 5:
            default: minF = GL_LINEAR_MIPMAP_LINEAR;  break;
        }
        glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, minF);
        glSamplerParameterf(sampler, GL_TEXTURE_MIN_LOD, minLOD);
        glSamplerParameterf(sampler, GL_TEXTURE_MAX_LOD, (maxLOD > minLOD) ? maxLOD : minLOD);
        glSamplerParameterf(sampler, GL_TEXTURE_LOD_BIAS, lodBias);

        int anisoLevel = 1;
        if      (maxAniso == 1) anisoLevel = 2;
        else if (maxAniso >= 2) anisoLevel = 4;

        bool useAniso = (gxToGLFilter(minFilter & 1) == GL_LINEAR) &&
                        (gxToGLFilter(magFilter)      == GL_LINEAR);
        if (useAniso) {
            glSamplerParameterf(sampler, GL_TEXTURE_MAX_ANISOTROPY_EXT,
                                (float)anisoLevel);
        }
    } else {
        glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, gxToGLFilter(minFilter));
        glSamplerParameterf(sampler, GL_TEXTURE_MIN_LOD, minLOD);
        glSamplerParameterf(sampler, GL_TEXTURE_MAX_LOD, (maxLOD > 0.0f) ? maxLOD : 0.0f);
    }

    {
        std::lock_guard<std::mutex> cacheLock(s_samplerCacheMutex);
        auto [it, inserted] = s_samplerCache.emplace(key, sampler);
        if (!inserted) {
            glDeleteSamplers(1, &sampler);
            sampler = it->second;
        }
    }
    return (u64)sampler;
}

RFGPUHandle RFBackendGL::samplerGetOrCreate(
                                              u8 wrapS, u8 wrapT,
                                              u8 minFilter, u8 magFilter,
                                              f32 lodBias, u8 maxAniso,
                                              f32 minLOD, f32 maxLOD) {
    if (!rfGLAcquireContext()) return 0;
    u64 sampler = rfGLSamplerGetOrCreateInternal(wrapS, wrapT, minFilter, magFilter,
                                                 minLOD, maxLOD, lodBias, maxAniso);
    rfGLReleaseContext();
    return (RFGPUHandle)sampler;
}

namespace {
struct RFPendingTexUpload {
    GLuint texture;
    u8* transfer;
    u16 width;
    u16 height;
    bool generateMips;
    bool allocateStorage;
    int numLevels;
};

struct RFPendingTexCreate {
    u16 width;
    u16 height;
    int numLevels;
    u8* rgbaData;
};

std::mutex s_pendingTexCreateMutex;
std::vector<RFPendingTexCreate> s_pendingTexCreates;
std::mutex s_pendingTexUploadsMutex;
}
static std::vector<RFPendingTexUpload, RFHostAllocator<RFPendingTexUpload> > s_pendingTexUploads;

static bool rfGLTextureHasPendingUpload(GLuint texId) {
    if (!texId) return false;
    std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
    for (const auto& pending : s_pendingTexUploads) {
        if (pending.texture == texId)
            return true;
    }
    return false;
}

static void rfGLTextureFlushUploadsInternal(void) {
    std::vector<RFPendingTexUpload, RFHostAllocator<RFPendingTexUpload> > pending;
    {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        if (s_pendingTexUploads.empty()) {
            return;
        }
        pending.swap(s_pendingTexUploads);
    }
    for (auto& p : pending) {
        glBindTexture(GL_TEXTURE_2D, p.texture);
        if (p.allocateStorage) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, p.width, p.height, 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, p.numLevels > 1 ? p.numLevels - 1 : 0);
        }
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, p.width, p.height,
                        GL_RGBA, GL_UNSIGNED_BYTE, p.transfer);
        if (p.generateMips) glGenerateMipmap(GL_TEXTURE_2D);
        free(p.transfer);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

static bool rfGLTextureHasPendingUploads(void) {
    std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
    return !s_pendingTexUploads.empty();
}

static bool rfGLTextureLevel0HasStorage(GLuint texId) {
    if (!texId || !glIsTexture(texId)) return false;
    GLint levelW = 0;
    glBindTexture(GL_TEXTURE_2D, texId);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &levelW);
    glBindTexture(GL_TEXTURE_2D, 0);
    return levelW > 0;
}

void gl_textureFlushUploads() {
    if (rfGLIsContextHeld()) {
        rfGLTextureFlushUploadsInternal();
        return;
    }
    if (!rfGLAcquireContext()) return;
    rfGLTextureFlushUploadsInternal();
    rfGLReleaseContext();
}

static GLuint rfGLTextureCreateInternal(u16 width, u16 height,
                                        const u8* rgbaData, int numLevels) {
    if (!rgbaData || width == 0 || height == 0) return 0;
    if (numLevels < 1) numLevels = 1;

    GLuint tex = 0;
    glGenTextures(1, &tex);
    if (!tex) {
        return 0;
    }

    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    if (numLevels > 1) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, numLevels - 1);
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    }

    u32 dataSize = (u32)width * (u32)height * 4u;
    u8* copy = (u8*)malloc(dataSize);
    if (!copy) {
        glDeleteTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, 0);
        return 0;
    }
    memcpy(copy, rgbaData, dataSize);

    RFPendingTexUpload pending = {};
    pending.texture      = tex;
    pending.width        = width;
    pending.height       = height;
    pending.generateMips = (numLevels > 1);
    pending.transfer     = copy;
    {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        s_pendingTexUploads.push_back(pending);
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

void RFBackendGL::textureFlushUploads() { gl_textureFlushUploads(); }

namespace {
constexpr size_t kTexNamePoolTarget = 512;
std::mutex s_texNamePoolMutex;
std::vector<GLuint> s_texNamePool;
}

static void rfGLRefillTextureNamePool(void) {
    std::lock_guard<std::mutex> lock(s_texNamePoolMutex);
    if (s_texNamePool.size() >= kTexNamePoolTarget) return;
    const size_t needed = kTexNamePoolTarget - s_texNamePool.size();
    const size_t old = s_texNamePool.size();
    s_texNamePool.resize(kTexNamePoolTarget);
    glGenTextures((GLsizei)needed, s_texNamePool.data() + old);
}

static GLuint rfGLTextureCreatePooled(u16 width, u16 height, const u8* rgbaData, int numLevels) {
    if (!rgbaData || width == 0 || height == 0) return 0;
    if (numLevels < 1) numLevels = 1;

    GLuint tex = 0;
    {
        std::lock_guard<std::mutex> lock(s_texNamePoolMutex);
        if (s_texNamePool.empty()) return 0;
        tex = s_texNamePool.back();
        s_texNamePool.pop_back();
    }

    const u32 dataSize = (u32)width * (u32)height * 4u;
    u8* copy = (u8*)malloc(dataSize);
    if (!copy) {
        std::lock_guard<std::mutex> lock(s_texNamePoolMutex);
        s_texNamePool.push_back(tex);
        return 0;
    }
    memcpy(copy, rgbaData, dataSize);

    RFPendingTexUpload pending = {};
    pending.texture         = tex;
    pending.width           = width;
    pending.height          = height;
    pending.generateMips    = (numLevels > 1);
    pending.allocateStorage = true;
    pending.numLevels       = numLevels;
    pending.transfer        = copy;
    {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        s_pendingTexUploads.push_back(pending);
    }
    return tex;
}

extern "C" void rfGLFlushDeferredTextureCreates(void) {
    rfGLRefillTextureNamePool();
    std::vector<RFPendingTexCreate> pending;
    {
        std::lock_guard<std::mutex> lock(s_pendingTexCreateMutex);
        pending.swap(s_pendingTexCreates);
    }
    for (RFPendingTexCreate& req : pending) {
        if (req.rgbaData) {
            rfGLTextureCreateInternal(req.width, req.height, req.rgbaData, req.numLevels);
            free(req.rgbaData);
        }
    }
}

RFGPUHandle RFBackendGL::textureCreate(u16 width, u16 height,
                                          const u8* rgbaData, int numLevels) {
    if (!rgbaData || width == 0 || height == 0) return 0;
    if (numLevels < 1) numLevels = 1;

    if (!rfGLAcquireContext()) return 0;
    GLuint tex = rfGLTextureCreateInternal(width, height, rgbaData, numLevels);
    rfGLReleaseContext();
    return (RFGPUHandle)tex;
}

void RFBackendGL::textureDestroy(RFGPUHandle tex) {
    if (!rfGLAcquireContext()) return;
    GLuint id = (GLuint)tex;
    if (id) glDeleteTextures(1, &id);
    rfGLReleaseContext();
}
static void createWhiteTexture(void) {
    u8 white[4] = {255, 255, 255, 255};
    s_whiteTexture = rfGLTextureCreateInternal(1, 1, white, 1);
    rfGLTextureFlushUploadsInternal();

    glGenSamplers(1, &s_defaultSampler);
    glSamplerParameteri(s_defaultSampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glSamplerParameteri(s_defaultSampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glSamplerParameteri(s_defaultSampler, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glSamplerParameteri(s_defaultSampler, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glSamplerParameteri(s_defaultSampler, GL_TEXTURE_WRAP_R, GL_REPEAT);

    u8 black[4] = {0, 0, 0, 0};
    s_blackTexture = rfGLTextureCreateInternal(1, 1, black, 1);
    rfGLTextureFlushUploadsInternal();

    glGenSamplers(1, &s_bgCopySampler);
    glSamplerParameteri(s_bgCopySampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glSamplerParameteri(s_bgCopySampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(s_bgCopySampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(s_bgCopySampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(s_bgCopySampler, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
}

static u8 s_glEfbCreateMipLevels = 1;

namespace {
static RFEfbDestTable s_efbTable;
static std::recursive_mutex s_efbTableMutex;
static GLuint s_efbDeferredDestroy[RF_GPU_MAX_EFB_COPIES];
static int s_efbDeferredDestroyCount = 0;

static void gl_efbDeferDestroy(GLuint tex) {
    if (!tex) return;
    for (int i = 0; i < s_efbDeferredDestroyCount; i++) {
        if (s_efbDeferredDestroy[i] == tex) return;
    }
    if (s_efbDeferredDestroyCount < RF_GPU_MAX_EFB_COPIES) {
        s_efbDeferredDestroy[s_efbDeferredDestroyCount++] = tex;
    } else {
        glDeleteTextures(1, &tex);
    }
}

static RFEfbTexHandle gl_efbTableCreate(u16 w, u16 h, u8 isDepth, void* ctx) {
    (void)ctx;
    (void)isDepth;
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    u16 levelW = w;
    u16 levelH = h;
    for (u8 level = 0; level < s_glEfbCreateMipLevels; level++) {
        glTexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA8, levelW, levelH, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, nullptr);
        if (levelW > 1)
            levelW = (u16)(levelW >> 1);
        if (levelH > 1)
            levelH = (u16)(levelH >> 1);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)(s_glEfbCreateMipLevels - 1));
    glBindTexture(GL_TEXTURE_2D, 0);
    return (RFEfbTexHandle)tex;
}

static void gl_efbTableDestroy(RFEfbTexHandle handle, RFEfbDestroyMode mode, void* ctx) {
    (void)ctx;
    GLuint tex = (GLuint)handle;
    if (!tex) return;
    if (mode == RF_EFB_DESTROY_NOW)
        glDeleteTextures(1, &tex);
    else
        gl_efbDeferDestroy(tex);
}

static void gl_efbTableEnsureInit(void) {
    static bool s_inited = false;
    if (s_inited) return;
    RFEfbDestTableOps ops = {};
    ops.create = gl_efbTableCreate;
    ops.destroy = gl_efbTableDestroy;
    rfEfbDestTableInit(&s_efbTable, &ops, 0, 0);
    s_inited = true;
}
}

void RFBackendGL::efbFlushDeferredDestroy() {
    std::lock_guard<std::recursive_mutex> deferLock(s_efbTableMutex);
    for (int i = 0; i < s_efbDeferredDestroyCount; i++) {
        if (s_efbDeferredDestroy[i])
            glDeleteTextures(1, &s_efbDeferredDestroy[i]);
    }
    s_efbDeferredDestroyCount = 0;
    std::lock_guard<std::recursive_mutex> tableLock(s_efbTableMutex);
    gl_efbTableEnsureInit();
    rfEfbDestTableAdvanceFrame(&s_efbTable);
}

extern "C" int rfRendererGetGameWidth(void);
extern "C" int rfRendererGetGameHeight(void);

void gl_efbComputeCap(u8 isDepth, u16 w, u16 h, u16* uw, u16* uh) {
    int gw = rfRendererGetGameWidth();
    int gh = rfRendererGetGameHeight();
    rainfall::render::efb::computeExtent(isDepth, w, h, g_rfRenderState.renderWidth, g_rfRenderState.renderHeight,
                           gw, gh, 0, uw, uh);
}

RFGPUHandle gl_efbGetOrCreate(const void* destPtr, u16 w, u16 h, u8 isDepth) {
    const bool haveContext = rfGLAcquireContext();
    std::lock_guard<std::recursive_mutex> tableLock(s_efbTableMutex);
    gl_efbTableEnsureInit();
    u16 uw, uh;
    gl_efbComputeCap(isDepth, w, h, &uw, &uh);
    RFGPUHandle handle = (RFGPUHandle)rfEfbDestTableGetOrCreate(&s_efbTable, destPtr, w, h, uw, uh, isDepth);
    if (haveContext) rfGLReleaseContext();
    return handle;
}

RFGPUHandle RFBackendGL::efbGetOrCreate(const void* destPtr, u16 w, u16 h, u8 isDepth) {
    return gl_efbGetOrCreate(destPtr, w, h, isDepth);
}

void RFBackendGL::efbSetCreateMipLevels(u8 levels) {
    s_glEfbCreateMipLevels = levels > 0 ? levels : 1;
}

void gl_efbNoteIsCtf(const void* destPtr, u8 isCtf) {
    std::lock_guard<std::recursive_mutex> tableLock(s_efbTableMutex);
    gl_efbTableEnsureInit();
    rfEfbDestTableNoteIsCtf(&s_efbTable, destPtr, isCtf);
}

int gl_efbIsCtfDest(const void* destPtr) {
    std::lock_guard<std::recursive_mutex> tableLock(s_efbTableMutex);
    gl_efbTableEnsureInit();
    return rfEfbDestTableIsCtfDest(&s_efbTable, destPtr);
}

static int gl_efbIsKnownDest(const void* destPtr) {
    std::lock_guard<std::recursive_mutex> tableLock(s_efbTableMutex);
    gl_efbTableEnsureInit();
    return rfEfbDestTableIsKnownDest(&s_efbTable, destPtr);
}

int RFBackendGL::efbIsKnownDest(const void* destPtr) {
    return gl_efbIsKnownDest(destPtr);
}

static RFGPUHandle gl_efbLookupEx(const void* destPtr, u16 w, u16 h, int* outIsColorCopy) {
    std::lock_guard<std::recursive_mutex> tableLock(s_efbTableMutex);
    gl_efbTableEnsureInit();
    return (RFGPUHandle)rfEfbDestTableLookupEx(&s_efbTable, destPtr, w, h, outIsColorCopy);
}

static RFGPUHandle gl_efbLookup(const void* destPtr, u16 w, u16 h) {
    return gl_efbLookupEx(destPtr, w, h, nullptr);
}

RFGPUHandle RFBackendGL::efbLookup(const void* destPtr, u16 w, u16 h) {
    return gl_efbLookup(destPtr, w, h);
}

RFGPUHandle RFBackendGL::efbLookupEx(const void* destPtr, u16 w, u16 h, int* outIsColorCopy) {
    return gl_efbLookupEx(destPtr, w, h, outIsColorCopy);
}

int RFBackendGL::efbIsColorCopy(const void* destPtr) {
    std::lock_guard<std::recursive_mutex> tableLock(s_efbTableMutex);
    gl_efbTableEnsureInit();
    return rfEfbDestTableIsColorCopy(&s_efbTable, destPtr);
}

void RFBackendGL::efbCopyCleanup() {
    std::lock_guard<std::recursive_mutex> tableLock(s_efbTableMutex);
    gl_efbTableEnsureInit();
    rfEfbDestTableCleanup(&s_efbTable);
}

static void gl_efbInvalidateRange(uintptr_t start, uintptr_t end) {
    std::lock_guard<std::recursive_mutex> tableLock(s_efbTableMutex);
    gl_efbTableEnsureInit();
    rfEfbDestTableInvalidateRange(&s_efbTable, start, end);
}

static int glTexCacheCreateDeferralExpected(void) {
    return !rfGLIsContextHeld();
}

static SDL_GPUTexture* glTexCacheCreate(u16 w, u16 h, const u8* d, int lvl) {
    if (!rfGLIsContextHeld()) {
        return (SDL_GPUTexture*)(uintptr_t)rfGLTextureCreatePooled(w, h, d, lvl);
    }
    GLuint id = rfGLTextureCreateInternal(w, h, d, lvl);
    return (SDL_GPUTexture*)(uintptr_t)id;
}
static SDL_GPUTexture* glTexCacheCreateExplicit(u16 width, u16 height, int numLevels,
                                                const u8* const* mipData) {
    if (!mipData || width == 0 || height == 0 || numLevels < 1) return nullptr;
    if (!rfGLAcquireContext()) return nullptr;

    GLuint tex = 0;
    glGenTextures(1, &tex);
    if (!tex) {
        rfGLReleaseContext();
        return nullptr;
    }

    glBindTexture(GL_TEXTURE_2D, tex);
    if (numLevels > 1) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, numLevels - 1);
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    }

    for (int m = 0; m < numLevels; m++) {
        if (!mipData[m]) continue;
        u16 mw = (u16)((width >> m) > 0 ? (width >> m) : 1);
        u16 mh = (u16)((height >> m) > 0 ? (height >> m) : 1);
        glTexImage2D(GL_TEXTURE_2D, m, GL_RGBA8, mw, mh, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, mipData[m]);
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    rfGLReleaseContext();
    return (SDL_GPUTexture*)(uintptr_t)tex;
}
static void glTexCacheDestroy(SDL_GPUTexture* tex) {
    if (!rfGLAcquireContext()) return;
    GLuint id = (GLuint)(uintptr_t)tex;
    if (id) glDeleteTextures(1, &id);
    rfGLReleaseContext();
}
static SDL_GPUTexture* glTexCacheEFBLookup(const void* destPtr, u16 w, u16 h) {
    return (SDL_GPUTexture*)(uintptr_t)gl_efbLookup(destPtr, w, h);
}

extern "C" void gl_shaderInit();
extern "C" void gl_shaderPrecompile();

extern "C" void rfGLBackendBootstrapInit(void) {
    gl_shaderInit();

    RFPipelineCacheCallbacks pipelineCb = {};
    pipelineCb.createPipelineWithState = pipelineCacheCreate;
    pipelineCb.destroyPipeline = pipelineCacheDestroy;
    g_rfPipelineCache.init(pipelineCb);
    g_rfPipelineCache.clear();

    GLint uboAlign = 256;
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &uboAlign);
    if (uboAlign > 0)
        s_uniformBufferOffsetAlign = (u32)uboAlign;

    rainfall::shader::RFShaderGenBootstrapTarget target;
    target.language = RF_SHADER_LANG_GLSL;
    target.maxDrawInstances = RF_GL_MAX_DRAW_INSTANCES;
    target.explicitBindings = false;
    target.boneWithPrev = true;
    target.drawArray = true;
    std::string bootstrapVSSource = std::string(RF_GL_GLSL_VERSION) +
                                    rainfall::shader::rfShaderGenBootstrapVertex(target);
    std::string bootstrapFSSource = std::string(RF_GL_GLSL_VERSION) +
                                    rainfall::shader::rfShaderGenBootstrapFragment(target);
    s_bootstrapProgram = rfGLCompileProgramFromSources(bootstrapVSSource.c_str(), bootstrapFSSource.c_str());

    if (!s_bootstrapProgram) {
        RF_ERROR("gl", "failed to compile bootstrap shaders");
        return;
    }

    rfGLInitUniformStream(&s_drawUniformStream, RF_GL_DRAW_UNIFORM_STREAM_SIZE);
    rfGLInitUniformStream(&s_stateUniformStream, RF_GL_FRAME_UNIFORM_STREAM_SIZE);
    rfGLInitUniformStream(&s_boneUniformStream, RF_GL_FRAME_UNIFORM_STREAM_SIZE);
    rfGLInitUniformStream(&s_fragUniformStream, RF_GL_FRAME_UNIFORM_STREAM_SIZE);
    rfGLInitUniformStream(&s_fragPaletteUniformStream, RF_GL_FRAME_UNIFORM_STREAM_SIZE);
    if (!s_drawUniformStream.persistent)
        rfGLInitUniformStream(&s_drawInstStream, RF_GL_INST_UNIFORM_STREAM_SIZE);
    rfGLInvalidateCachedDrawStateInternal();

    s_bootstrapPipelineTriList   = createPipelineWithState(s_bootstrapProgram,
                                                            GL_TRIANGLES, nullptr);
    s_bootstrapPipelineTriStrip  = createPipelineWithState(s_bootstrapProgram,
                                                            GL_TRIANGLE_STRIP, nullptr);
    s_bootstrapPipelineLineList  = createPipelineWithState(s_bootstrapProgram,
                                                            GL_LINES, nullptr);
    s_bootstrapPipelineLineStrip = createPipelineWithState(s_bootstrapProgram,
                                                            GL_LINE_STRIP, nullptr);
    s_bootstrapPipelinePoints    = createPipelineWithState(s_bootstrapProgram,
                                                            GL_POINTS, nullptr);

    createWhiteTexture();

    {
        RFTextureCacheCallbacks texCb = {};
        texCb.textureCreate  = glTexCacheCreate;
        texCb.textureCreateExplicit = glTexCacheCreateExplicit;
        texCb.textureDestroy = glTexCacheDestroy;
        texCb.efbLookup      = glTexCacheEFBLookup;
        texCb.efbIsKnownDest = gl_efbIsKnownDest;
        texCb.efbInvalidateRange = gl_efbInvalidateRange;
        texCb.textureCreateDeferralExpected = glTexCacheCreateDeferralExpected;
        g_rfTextureCache.init(texCb, (RFPaletteEntry*)g_palettes);
    }

    rfGLPipelinePrecompileFromDisk();
}

extern "C" void rfGLBackendBootstrapShutdown(void) {
    rfGLInvalidateCachedDrawStateInternal();
    rfGLShutdownUniformStream(&s_drawUniformStream);
    rfGLShutdownUniformStream(&s_stateUniformStream);
    rfGLShutdownUniformStream(&s_boneUniformStream);
    rfGLShutdownUniformStream(&s_fragUniformStream);
    rfGLShutdownUniformStream(&s_fragPaletteUniformStream);
    rfGLShutdownUniformStream(&s_drawInstStream);

    g_rfPipelineCache.clear();
    g_rfPipelineCache.shutdown();

    if (s_bootstrapPipelineTriList)   { delete s_bootstrapPipelineTriList;   s_bootstrapPipelineTriList   = nullptr; }
    if (s_bootstrapPipelineTriStrip)  { delete s_bootstrapPipelineTriStrip;  s_bootstrapPipelineTriStrip  = nullptr; }
    if (s_bootstrapPipelineLineList)  { delete s_bootstrapPipelineLineList;  s_bootstrapPipelineLineList  = nullptr; }
    if (s_bootstrapPipelineLineStrip) { delete s_bootstrapPipelineLineStrip; s_bootstrapPipelineLineStrip = nullptr; }
    if (s_bootstrapPipelinePoints)    { delete s_bootstrapPipelinePoints;    s_bootstrapPipelinePoints    = nullptr; }
    if (s_bootstrapProgram) { glDeleteProgram(s_bootstrapProgram); s_bootstrapProgram = 0; }

    for (auto& pair : s_samplerCache) glDeleteSamplers(1, &pair.second);
    s_samplerCache.clear();

    if (s_defaultSampler) { glDeleteSamplers(1, &s_defaultSampler); s_defaultSampler = 0; }
    if (s_whiteTexture)   { glDeleteTextures(1, &s_whiteTexture);   s_whiteTexture   = 0; }
    if (s_bgCopySampler)  { glDeleteSamplers(1, &s_bgCopySampler);  s_bgCopySampler  = 0; }
    if (s_blackTexture)   { glDeleteTextures(1, &s_blackTexture);   s_blackTexture   = 0; }

    {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        for (auto& p : s_pendingTexUploads) free(p.transfer);
        s_pendingTexUploads.clear();
    }

    if (g_rfBackend) {
        g_rfBackend->efbCopyCleanup();
        g_rfBackend->efbFlushDeferredDestroy();
        g_rfBackend->shaderShutdown();
    }
}

static constexpr u32 kDrawVtxUniformStride =
    (u32)((sizeof(RFGPUDrawVtxUniforms) + 15u) & ~15u);

static bool rfGLDrawCommandsShareInstanceBatch(const RFGPUDrawCommand& a,
                                                const RFGPUDrawCommand& b) {
    if (!s_instancingEnabled) return false;
    if (b.vertexCount == 0 || b.vertexCount == 1) return false;
    if (a.orthographicProjection || b.orthographicProjection) return false;
    if (a.vertexBufferHandle != b.vertexBufferHandle) return false;
    if (a.vertexOffset != b.vertexOffset) return false;
    if (a.vertexCount != b.vertexCount) return false;
    if (a.indexOffset != b.indexOffset) return false;
    if (a.indexCount != b.indexCount) return false;
    if (a.primitiveType != b.primitiveType) return false;
    if (a.pipelineKey != b.pipelineKey) return false;
    if (a.shaderHash != b.shaderHash) return false;
    if (a.boneVtxUniformOffset != b.boneVtxUniformOffset) return false;
    if (a.stateVtxUniformOffset != b.stateVtxUniformOffset) return false;
    if (a.fragUniformOffset != b.fragUniformOffset) return false;
    if (a.fragPaletteUniformOffset != b.fragPaletteUniformOffset) return false;
    if (a.numTexBindings != b.numTexBindings) return false;
    if (a.texBindingsOffset != b.texBindingsOffset) return false;
    if (a.texBindingsHash != b.texBindingsHash) return false;
    if (memcmp(&a.viewport, &b.viewport, sizeof(RFGPUViewport)) != 0) return false;
    if (memcmp(&a.scissor, &b.scissor, sizeof(RFGPUScissor)) != 0) return false;
    return true;
}

static inline bool rfGLViewportEqual(const RFGPUViewport& a, const RFGPUViewport& b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h && a.minDepth == b.minDepth &&
           a.maxDepth == b.maxDepth;
}

static inline bool rfGLScissorEqual(const RFGPUScissor& a, const RFGPUScissor& b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

struct RFGLResolvedTextureBinding {
    GLuint texture;
    bool clampToEdge;
};

static RFGLResolvedTextureBinding rfGLResolveTextureBinding(const RFGPUFrameData* frame,
                                                            const RFGPUTexBinding& binding) {
    RFGLResolvedTextureBinding resolved = {};

    if (binding.texture && binding.texture != binding.sourceData) {
        GLuint texId = (GLuint)(uintptr_t)binding.texture;
        if (rfGLTextureHasPendingUpload(texId))
            rfGLTextureFlushUploadsInternal();
        if (rfGLTextureLevel0HasStorage(texId)) {
            void* cachedGpu =
                binding.sourceData ? g_rfTextureCache.lookupCached(binding.sourceData) : nullptr;
            if (!cachedGpu || cachedGpu == binding.texture) {
                resolved.texture = texId;
                return resolved;
            }
        }
    }

    if (!binding.sourceData || binding.width == 0 || binding.height == 0 ||
        binding.width > 4096 || binding.height > 4096) {
        return resolved;
    }

    GLuint efbTex = (GLuint)gl_efbLookup(binding.sourceData, binding.width, binding.height);
    if (efbTex) {
        resolved.texture = efbTex;
        resolved.clampToEdge = true;
        return resolved;
    }

    bool isEFB = false;
    void* gpuTex = nullptr;
    const u8* snapRGBA = nullptr;
    u8 snapFmt = 0;
    u16 snapEntries = 0;
    u64 snapHash = 0;
    if (binding.paletteSnapshotIdx != RF_GPU_PALETTE_SNAPSHOT_NONE) {
        snapRGBA = rainfall::frame::getPaletteSnapshot(frame, binding.paletteSnapshotIdx,
                                                &snapFmt, &snapEntries, &snapHash);
    }
    if (snapRGBA) {
        gpuTex = g_rfTextureCache.getOrDecodeWithPalette(
            binding.sourceData, binding.width, binding.height, binding.format,
            binding.wrapS, binding.wrapT, binding.minFilter, binding.magFilter,
            snapRGBA, snapFmt, snapEntries, snapHash, binding.maxLOD, &isEFB);
    } else {
        gpuTex = g_rfTextureCache.getOrDecode(binding.sourceData, binding.width, binding.height,
                                              binding.format, binding.wrapS, binding.wrapT,
                                              binding.minFilter, binding.magFilter,
                                              binding.tlutIdx, binding.maxLOD, &isEFB);
    }
    if (rfGLTextureHasPendingUploads()) {
        rfGLTextureFlushUploadsInternal();
    }
    if (gpuTex) {
        resolved.texture = (GLuint)(uintptr_t)gpuTex;
        resolved.clampToEdge = isEFB;
    }
    return resolved;
}

static bool rfGLTexBindingEqual(const RFGPUTexBinding& a, const RFGPUTexBinding& b) {
    return a.texture == b.texture &&
           a.sourceData == b.sourceData &&
           a.width == b.width &&
           a.height == b.height &&
           a.wrapS == b.wrapS &&
           a.wrapT == b.wrapT &&
           a.minFilter == b.minFilter &&
           a.magFilter == b.magFilter &&
           a.format == b.format &&
           a.maxAniso == b.maxAniso &&
           a.tlutIdx == b.tlutIdx &&
           a.lodBias == b.lodBias;
}

static bool rfGPUTexBindingArrayEqual(const RFGPUTexBinding* a, const RFGPUTexBinding* b, u8 count) {
    for (u8 i = 0; i < count; i++) {
        if (!rfGLTexBindingEqual(a[i], b[i])) return false;
    }
    return true;
}

static void rfGLPrepareTexBinding(const RFGPUFrameData* frame, RFGPUTexBinding* binding) {
    if (!binding) return;

    const int isCtf = binding->sourceData && gl_efbIsCtfDest(binding->sourceData);
    const int applySmallEfbLod =
        !isCtf && !binding->texture && binding->sourceData && binding->width > 0 && g_rfBackend &&
        g_rfBackend->efbIsKnownDest(binding->sourceData);
    int gw = g_rfRenderState.gameWidth > 0 ? g_rfRenderState.gameWidth : 640;
    f32 effectiveLodBias = binding->lodBias;
    u8 effectiveMinFilter = binding->minFilter;
    u8 effectiveMagFilter = binding->magFilter;
    rainfall::render::efb::applyTexSamplerPolicy(applySmallEfbLod, binding->width, gw, binding->lodBias,
                               binding->minFilter, binding->magFilter, &effectiveLodBias,
                               &effectiveMinFilter, &effectiveMagFilter);

    RFGLResolvedTextureBinding resolved = {};
    if (!binding->texture && binding->sourceData) {
        resolved = rfGLResolveTextureBinding(frame, *binding);
        if (resolved.texture)
            binding->texture = (void*)(uintptr_t)resolved.texture;
    } else if (binding->texture) {
        GLuint texId = (GLuint)(uintptr_t)binding->texture;
        if (rfGLTextureHasPendingUpload(texId))
            rfGLTextureFlushUploadsInternal();
        resolved.texture = texId;
        if (binding->sourceData) {
            GLuint efbTex =
                (GLuint)gl_efbLookup(binding->sourceData, binding->width, binding->height);
            if (efbTex) {
                resolved.texture = efbTex;
                resolved.clampToEdge = true;
                binding->texture = (void*)(uintptr_t)efbTex;
            }
        }
    }

    if (!binding->sampler && (binding->texture || binding->sourceData)) {
        u8 wrapS = resolved.clampToEdge ? 0 : binding->wrapS;
        u8 wrapT = resolved.clampToEdge ? 0 : binding->wrapT;
        f32 maxLOD = (binding->maxLODFloat > 0.0f) ? binding->maxLODFloat : (f32)binding->maxLOD;
        GLuint samplerId = rfGLSamplerGetOrCreateInternal(
            wrapS, wrapT, effectiveMinFilter, effectiveMagFilter,
            binding->minLOD, maxLOD,
            effectiveLodBias, binding->maxAniso);
        if (samplerId)
            binding->sampler = (void*)(uintptr_t)samplerId;
    }
}

static void rfGLEnsurePreparedUniformCapacity(u32 commandCount) {
    if (s_prepDrawRangeOff.size() < commandCount) {
        s_prepDrawRangeOff.resize(commandCount);
        s_prepStateRangeOff.resize(commandCount);
        s_prepBoneRangeOff.resize(commandCount);
        s_prepFragRangeOff.resize(commandCount);
        s_prepFragPaletteRangeOff.resize(commandCount);
    }
}

static void rfGLPrepareUniformStreams(RFGPUFrameData* frame, u32 startCmd, u32 endCmd) {
    if (!frame || startCmd >= endCmd) return;

    rfGLBeginUniformStreamUpload(&s_drawUniformStream);
    rfGLBeginUniformStreamUpload(&s_drawInstStream);
    rfGLBeginUniformStreamUpload(&s_stateUniformStream);
    rfGLBeginUniformStreamUpload(&s_boneUniformStream);
    rfGLBeginUniformStreamUpload(&s_fragUniformStream);
    rfGLBeginUniformStreamUpload(&s_fragPaletteUniformStream);

    rfGLEnsurePreparedUniformCapacity(endCmd);

    static const RFGPUBoneVtxUniforms s_noBoneVtxUniforms = {};
    static RFGPUBoneVtxUniforms s_packedBoneVtx;
    static RFGPUDrawVtxUniforms s_packedDrawVtx;
    static RFGPUStateVtxUniforms s_packedStateVtx;

    static constexpr u32 kNoSrc   = 0xFFFFFFFFu;
    static constexpr u32 kInitSrc = 0xFFFFFFFEu;
    u32 lastDrawSrc = kInitSrc,         lastDrawRange = 0;
    u32 lastStateSrc = kInitSrc,        lastStateRange = 0;
    u32 lastBoneSrc = kInitSrc,         lastBoneRange = 0;
    u32 lastFragSrc = kInitSrc,         lastFragRange = 0;
    u32 lastFragPaletteSrc = kInitSrc,  lastFragPaletteRange = 0;

    for (u32 i = startCmd; i < endCmd; i++) {
        const RFGPUDrawCommand& cmd = frame->commands[i];
        if (cmd.vertexCount == 0) continue;

        {
            if (cmd.drawVtxUniformOffset != lastDrawSrc) {
                const RFGPUDrawVtxUniforms* src =
                    (const RFGPUDrawVtxUniforms*)(frame->uniformBuffer + cmd.drawVtxUniformOffset);
                rfPackDrawVtxUniformsColumnMajor(&s_packedDrawVtx, src);
                lastDrawRange =
                    rfGLStreamUpload(&s_drawUniformStream, &s_packedDrawVtx,
                                     sizeof(RFGPUDrawVtxUniforms), s_uniformBufferOffsetAlign);
                lastDrawSrc = cmd.drawVtxUniformOffset;
            }
            s_prepDrawRangeOff[i] = lastDrawRange;
        }

        {
            if (cmd.stateVtxUniformOffset != lastStateSrc) {
                const RFGPUStateVtxUniforms* su =
                    (const RFGPUStateVtxUniforms*)(frame->uniformBuffer + cmd.stateVtxUniformOffset);
                rfPackStateVtxUniformsColumnMajor(&s_packedStateVtx, su);
                lastStateRange =
                    rfGLStreamUpload(&s_stateUniformStream, &s_packedStateVtx,
                                     sizeof(RFGPUStateVtxUniforms), s_uniformBufferOffsetAlign);
                lastStateSrc = cmd.stateVtxUniformOffset;
            }
            s_prepStateRangeOff[i] = lastStateRange;
        }

        {
            if (cmd.boneVtxUniformOffset != lastBoneSrc) {
                const RFGPUBoneVtxUniforms* bu = &s_noBoneVtxUniforms;
                if (cmd.boneVtxUniformOffset != kNoSrc) {
                    bu = (const RFGPUBoneVtxUniforms*)(frame->uniformBuffer + cmd.boneVtxUniformOffset);
                }
                rfPackBoneVtxUniformsColumnMajor(&s_packedBoneVtx, bu);
                lastBoneRange =
                    rfGLStreamUpload(&s_boneUniformStream, &s_packedBoneVtx,
                                     sizeof(RFGPUBoneVtxUniforms), s_uniformBufferOffsetAlign);
                lastBoneSrc = cmd.boneVtxUniformOffset;
            }
            s_prepBoneRangeOff[i] = lastBoneRange;
        }

        {
            if (cmd.fragUniformOffset != lastFragSrc) {
                const void* fu = frame->uniformBuffer + cmd.fragUniformOffset;
                lastFragRange =
                    rfGLStreamUpload(&s_fragUniformStream, fu, sizeof(RFGPUFragUniforms),
                                     s_uniformBufferOffsetAlign);
                lastFragSrc = cmd.fragUniformOffset;
            }
            s_prepFragRangeOff[i] = lastFragRange;
        }

        if (cmd.fragPaletteUniformOffset != kNoSrc) {
            if (cmd.fragPaletteUniformOffset != lastFragPaletteSrc) {
                const void* pu = frame->uniformBuffer + cmd.fragPaletteUniformOffset;
                lastFragPaletteRange =
                    rfGLStreamUpload(&s_fragPaletteUniformStream, pu,
                                     sizeof(RFGPUFragPaletteUniforms), s_uniformBufferOffsetAlign);
                lastFragPaletteSrc = cmd.fragPaletteUniformOffset;
            }
            s_prepFragPaletteRangeOff[i] = lastFragPaletteRange;
        } else {
            s_prepFragPaletteRangeOff[i] = kNoSrc;
        }
    }

    rfGLEndUniformStreamUpload(&s_drawUniformStream);
    rfGLEndUniformStreamUpload(&s_drawInstStream);
    rfGLEndUniformStreamUpload(&s_stateUniformStream);
    rfGLEndUniformStreamUpload(&s_boneUniformStream);
    rfGLEndUniformStreamUpload(&s_fragUniformStream);
    rfGLEndUniformStreamUpload(&s_fragPaletteUniformStream);

    s_uniformStreamsPrepared = true;
}

extern "C" void rfGLPrepareUniformStreamsForFrame(RFGPUFrameData* frame) {
    if (!frame || frame->commandCount == 0) return;
    s_uniformStreamsPrepared = false;
    rfGLPrepareUniformStreams(frame, 0, frame->commandCount);
}

static void rfGLPrepareDrawResources(RFGPUFrameData* frame, u32 startCmd, u32 endCmd) {
    if (!frame || startCmd >= endCmd) return;

    for (u32 i = startCmd; i < endCmd; i++) {
        RFGPUDrawCommand& cmd = frame->commands[i];
        if (cmd.vertexCount == 0) continue;

        if (!cmd.resolvedPipeline && cmd.shaderHash != 0) {
            const RFShaderConfig* shaderConfig = nullptr;
            if (cmd.shaderConfigOffset != 0xFFFFFFFFu) {
                shaderConfig =
                    (const RFShaderConfig*)(frame->uniformBuffer + cmd.shaderConfigOffset);
            }
            cmd.resolvedPipeline = getOrCreatePipeline(cmd.shaderHash, cmd.primitiveType,
                                                       &cmd.renderState, shaderConfig);
        }

        if (cmd.numTexBindings == 0 ||
            cmd.texBindingsOffset == RF_GPU_TEXBINDINGS_OFFSET_NONE) {
            continue;
        }

        RFGPUTexBinding* texBindings =
            (RFGPUTexBinding*)(frame->texBindingsPool + cmd.texBindingsOffset);
        for (u8 t = 0; t < cmd.numTexBindings; t++)
            rfGLPrepareTexBinding(frame, &texBindings[t]);
    }

    if (rfGLTextureHasPendingUploads())
        rfGLTextureFlushUploadsInternal();
}

extern "C" void rfGLPrepareDrawCommandRange(RFGPUFrameData* frame, u32 startCmd, u32 endCmd) {
    if (!frame || startCmd >= endCmd) return;
    rfGLPrepareDrawResources(frame, startCmd, endCmd);
}
static bool rfGLDrawSamplesSceneDepth(const RFGPUDrawCommand& cmd) {
    return (cmd.flags & RF_DRAW_FLAG_SCENE_DEPTH) != 0 && cmd.vertexCount != 0 &&
           cmd.shaderConfigOffset != 0xFFFFFFFFu && cmd.renderState.depthTest &&
           cmd.renderState.depthFunc != GX_ALWAYS;
}

extern "C" int rfGLDrawRangeSamplesSceneDepth(const RFGPUFrameData* frame, u32 startCmd, u32 endCmd) {
    if (!frame)
        return 0;
    for (u32 i = startCmd; i < endCmd && i < frame->commandCount; i++) {
        if (rfGLDrawSamplesSceneDepth(frame->commands[i]))
            return 1;
    }
    return 0;
}

// TODO remove hack
static const float kGxRasterOffset = 1.0f / 12.0f;

extern "C" bool rfGLSetViewportF(float x, float y, float w, float h);

extern "C" void rfGLFlushDrawCommandRangeInternal(unsigned int vertexBuffer,
                                                    unsigned int vertexArray,
                                                    RFGPUFrameData* frame,
                                                    u32 startCmd, u32 endCmd,
                                                    int winVpX, int winVpY,
                                                    int winVpW, int winVpH) {
    if (!frame || startCmd >= endCmd) return;

    rfGLSetInstancingAllowed(true);
    const bool reversedDepth = rfGLReversedDepthActive();

    const RFGLPipeline* lastPipeline       = nullptr;
    u64                 lastVertexBufferHandle = 0xFFFFFFFFFFFFFFFFULL;
    unsigned int        lastVertexBuffer   = 0;
    RFGPUViewport       lastVp = {};
    RFGPUScissor        lastSc = {};
    bool                vpSet = false, scSet = false;
    u8                  lastNumTexBindings = s_flushNumTexBindings;
    u32                 lastTexBindingsOffset = s_flushTexBindingsOffset;
    bool                texBindingsSet = s_flushTexCacheValid;
    u32                 lastDrawRangeOff = 0xFFFFFFFFu;
    u32                 lastBoneRangeOff = 0xFFFFFFFFu;
    u32                 lastStateRangeOff = 0xFFFFFFFFu;
    u32                 lastFragRangeOff = 0xFFFFFFFFu;
    u32                 lastFragPaletteRangeOff = 0xFFFFFFFFu;
    u32                 lastBoundDrawRangeOff = 0xFFFFFFFFu;
    GLuint              lastBoundDrawBuf = 0;
    u32                 lastBoundBoneRangeOff = 0xFFFFFFFFu;
    u32                 lastBoundStateRangeOff = 0xFFFFFFFFu;
    u32                 lastBoundFragRangeOff = 0xFFFFFFFFu;
    u32                 lastBoundFragPaletteRangeOff = 0xFFFFFFFFu;

    float scaleX = (float)winVpW / s_gameBaseW;
    float scaleY = (float)winVpH / s_gameBaseH;

    if (!s_uniformStreamsPrepared) {
        rfGLPrepareUniformStreams(frame, startCmd, endCmd);
    }

    if (s_lastBoundDrawVao != vertexArray) {
        glBindVertexArray(vertexArray);
        s_lastBoundDrawVao = vertexArray;
    }

    static RFGPUDrawVtxUniforms s_drawInstRepack[RF_GL_MAX_DRAW_INSTANCES];

    for (u32 i = startCmd; i < endCmd; ) {
        RFGPUDrawCommand& cmd0 = frame->commands[i];
        if (cmd0.vertexCount == 0) {
            i++;
            continue;
        }
        if ((cmd0.renderState.cullMode & 3u) == 3u &&
        (cmd0.primitiveType == 0 || cmd0.primitiveType == 1)) {
            i++;
            continue;
        }

        const RFGLPipeline* pipeline = (const RFGLPipeline*)cmd0.resolvedPipeline;
        if (!pipeline && cmd0.shaderHash != 0) {
            const RFShaderConfig* shaderConfig = nullptr;
            if (cmd0.shaderConfigOffset != 0xFFFFFFFFu) {
                shaderConfig =
                    (const RFShaderConfig*)(frame->uniformBuffer + cmd0.shaderConfigOffset);
            }
            pipeline = getOrCreatePipeline(cmd0.shaderHash, cmd0.primitiveType,
                                           &cmd0.renderState, shaderConfig);
            cmd0.resolvedPipeline = (void*)pipeline;
        }

        u32 instanceCount = 1;
        u32 cmdSpan       = 1;
        while (i + cmdSpan < endCmd) {
            const RFGPUDrawCommand& cn = frame->commands[i + cmdSpan];
            if (cn.vertexCount == 0) {
                ++cmdSpan;
                continue;
            }
            if (instanceCount >= (u32)RF_GL_MAX_DRAW_INSTANCES) break;
            if (!rfGLDrawCommandsShareInstanceBatch(cmd0, cn)) break;
            ++instanceCount;
            ++cmdSpan;
        }
        const RFGPUDrawCommand& cmd = cmd0;

        const bool hasShaderPipeline = (pipeline != nullptr);
        if (!pipeline) pipeline = getBootstrapPipeline(cmd.primitiveType);
        if (!pipeline) {
            i++;
            continue;
        }

        if (pipeline != lastPipeline) {
            applyRenderState(pipeline);
            lastPipeline = pipeline;
#if RAINFALL_DEV_MODE
            rfDevStatsRecordPipelineSwitch();
#endif
        }

        if (cmd.vertexBufferHandle != lastVertexBufferHandle) {
            lastVertexBufferHandle = cmd.vertexBufferHandle;
            lastVertexBuffer = rfGLResolveVertexBufferHandle(cmd.vertexBufferHandle);
            if (!lastVertexBuffer)
                lastVertexBuffer = vertexBuffer;
            unsigned int drawVao = rfGLResolveVertexArrayHandle(cmd.vertexBufferHandle);
            if (!drawVao)
                drawVao = vertexArray;
            if (s_lastBoundDrawVao != drawVao) {
                glBindVertexArray(drawVao);
                s_lastBoundDrawVao = drawVao;
            }
        }

        if (!vpSet || !rfGLViewportEqual(cmd.viewport, lastVp)) {
            if (cmd.viewport.w > 0 && cmd.viewport.h > 0) {
                const float scaledX = cmd.viewport.x * scaleX;
                const float scaledY = cmd.viewport.y * scaleY;
                const float scaledW = cmd.viewport.w * scaleX;
                const float scaledH = cmd.viewport.h * scaleY;
                const GLint vLeft   = (GLint)floorf(scaledX + 0.5f);
                const GLint vTop    = (GLint)floorf(scaledY + 0.5f);
                const GLint vRight  = (GLint)floorf(scaledX + scaledW + 0.5f);
                const GLint vBottom = (GLint)floorf(scaledY + scaledH + 0.5f);
                GLint vx = winVpX + vLeft;
                GLint vy = winVpY + (GLint)winVpH - vBottom;
                GLsizei vw = (GLsizei)(vRight - vLeft);
                GLsizei vh = (GLsizei)(vBottom - vTop);
                if (!rfGLSetViewportF((float)winVpX + (cmd.viewport.x - kGxRasterOffset) * scaleX,
                                      (float)(winVpY + (GLint)winVpH) - (cmd.viewport.y - kGxRasterOffset + cmd.viewport.h) * scaleY,
                                      scaledW, scaledH)) {
                    glViewport(vx, vy, vw, vh);
                }
                if (reversedDepth) {
                    glDepthRange(1.0 - (GLdouble)cmd.viewport.maxDepth,
                                 1.0 - (GLdouble)cmd.viewport.minDepth);
                } else {
                    glDepthRange((GLdouble)cmd.viewport.minDepth, (GLdouble)cmd.viewport.maxDepth);
                }
            } else {
                glViewport(winVpX, winVpY, winVpW, winVpH);
                glDepthRange(0.0, 1.0);
            }
            lastVp = cmd.viewport;
            vpSet  = true;
        }

        if (!scSet || !rfGLScissorEqual(cmd.scissor, lastSc)) {
            if (cmd.scissor.w > 0 && cmd.scissor.h > 0) {
                glEnable(GL_SCISSOR_TEST);
                const GLint scLeft   = (GLint)floorf((float)cmd.scissor.x * scaleX + 0.5f);
                const GLint scTop    = (GLint)floorf((float)cmd.scissor.y * scaleY + 0.5f);
                const GLint scRight  = (GLint)floorf((float)(cmd.scissor.x + cmd.scissor.w) * scaleX + 0.5f);
                const GLint scBottom = (GLint)floorf((float)(cmd.scissor.y + cmd.scissor.h) * scaleY + 0.5f);
                GLint sx = winVpX + scLeft;
                GLint sy = winVpY + (GLint)winVpH - scBottom;
                GLsizei sw = (GLsizei)(scRight - scLeft);
                GLsizei sh = (GLsizei)(scBottom - scTop);
                glScissor(sx, sy, sw, sh);
            } else {
                glEnable(GL_SCISSOR_TEST);
                glScissor(winVpX, winVpY, winVpW, winVpH);
            }
            lastSc = cmd.scissor;
            scSet  = true;
        }

        GLuint drawBuf = s_drawUniformStream.buffer;
        if (instanceCount == 1) {
            lastDrawRangeOff = s_prepDrawRangeOff[i];
        } else {
            const u32 batchBytes = instanceCount * kDrawVtxUniformStride;
            bool drawUniformsContiguous = true;
            u32 packed = 0;
            u32 baseDrawOff = cmd0.drawVtxUniformOffset;
            for (u32 s = 0; s < cmdSpan && packed < instanceCount; ++s) {
                const RFGPUDrawCommand& c = frame->commands[i + s];
                if (c.vertexCount == 0) continue;
                if (c.drawVtxUniformOffset != baseDrawOff + packed * kDrawVtxUniformStride)
                    drawUniformsContiguous = false;
                ++packed;
            }
            if (drawUniformsContiguous) {
                for (u32 p = 0; p < instanceCount; ++p) {
                    const RFGPUDrawVtxUniforms* src = (const RFGPUDrawVtxUniforms*)(
                        frame->uniformBuffer + baseDrawOff + p * kDrawVtxUniformStride);
                    rfPackDrawVtxUniformsColumnMajor(&s_drawInstRepack[p], src);
                }
                drawBuf = rfGLUploadInstancedDrawUniforms(
                    s_drawInstRepack, (u32)(instanceCount * sizeof(RFGPUDrawVtxUniforms)),
                    &lastDrawRangeOff);
            } else {
                packed = 0;
                for (u32 s = 0; s < cmdSpan && packed < instanceCount; ++s) {
                    const RFGPUDrawCommand& c = frame->commands[i + s];
                    if (c.vertexCount == 0) continue;
                    const RFGPUDrawVtxUniforms* src =
                        (const RFGPUDrawVtxUniforms*)(frame->uniformBuffer +
                                                      c.drawVtxUniformOffset);
                    rfPackDrawVtxUniformsColumnMajor(&s_drawInstRepack[packed], src);
                    ++packed;
                }
                drawBuf = rfGLUploadInstancedDrawUniforms(
                    s_drawInstRepack, (u32)(packed * sizeof(RFGPUDrawVtxUniforms)),
                    &lastDrawRangeOff);
            }
        }

        lastStateRangeOff = s_prepStateRangeOff[i];
        lastBoneRangeOff = s_prepBoneRangeOff[i];
        lastFragRangeOff = s_prepFragRangeOff[i];
        if (cmd.fragPaletteUniformOffset != 0xFFFFFFFFu) {
            lastFragPaletteRangeOff = s_prepFragPaletteRangeOff[i];
        }

        if (lastDrawRangeOff != lastBoundDrawRangeOff || drawBuf != lastBoundDrawBuf) {
            glBindBufferRange(GL_UNIFORM_BUFFER, kBindDrawUniforms, drawBuf,
                              lastDrawRangeOff,
                              (GLsizeiptr)(instanceCount * kDrawVtxUniformStride));
            lastBoundDrawRangeOff = lastDrawRangeOff;
            lastBoundDrawBuf = drawBuf;
        }
        if (lastStateRangeOff != lastBoundStateRangeOff) {
            glBindBufferRange(GL_UNIFORM_BUFFER, kBindStateUniforms, s_stateUniformStream.buffer,
                              lastStateRangeOff, sizeof(RFGPUStateVtxUniforms));
            lastBoundStateRangeOff = lastStateRangeOff;
        }
        if (lastBoneRangeOff != lastBoundBoneRangeOff) {
            glBindBufferRange(GL_UNIFORM_BUFFER, kBindBoneUniforms, s_boneUniformStream.buffer,
                              lastBoneRangeOff, sizeof(RFGPUBoneVtxUniforms));
            lastBoundBoneRangeOff = lastBoneRangeOff;
        }
        if (lastFragRangeOff != lastBoundFragRangeOff) {
            glBindBufferRange(GL_UNIFORM_BUFFER, kBindFSUniforms, s_fragUniformStream.buffer,
                              lastFragRangeOff, sizeof(RFGPUFragUniforms));
            lastBoundFragRangeOff = lastFragRangeOff;
        }
        if (cmd.fragPaletteUniformOffset != 0xFFFFFFFFu &&
            lastFragPaletteRangeOff != lastBoundFragPaletteRangeOff) {
            glBindBufferRange(GL_UNIFORM_BUFFER, kBindFSPaletteUniforms,
                              s_fragPaletteUniformStream.buffer, lastFragPaletteRangeOff,
                              sizeof(RFGPUFragPaletteUniforms));
            lastBoundFragPaletteRangeOff = lastFragPaletteRangeOff;
        }

        if (hasShaderPipeline && cmd.numTexBindings > 0) {
            const RFGPUTexBinding* cmdBindings = (const RFGPUTexBinding*)(
                frame->texBindingsPool + cmd.texBindingsOffset);
            u8 numToBind = cmd.numTexBindings;
            if (numToBind > 8) numToBind = 8;

            bool texChanged =
                !texBindingsSet || numToBind != lastNumTexBindings ||
                cmd.texBindingsOffset != lastTexBindingsOffset ||
                !rfGPUTexBindingArrayEqual(cmdBindings, s_flushTexBindings, numToBind);

            if (texChanged) {
                for (u8 t = 0; t < numToBind; t++) {
                    GLuint texId = s_whiteTexture;
                    u64 samplerId = (u64)s_defaultSampler;
                    const RFGPUTexBinding& bind = cmdBindings[t];
                    if (bind.texture && bind.sampler) {
                        texId = (GLuint)(uintptr_t)bind.texture;
                        samplerId = (u64)bind.sampler;
                    } else if (bind.sourceData) {
                        RFGLResolvedTextureBinding resolved = rfGLResolveTextureBinding(frame, bind);
                        if (resolved.texture)
                            texId = resolved.texture;
                        if (bind.sampler)
                            samplerId = (u64)bind.sampler;
                        else if (resolved.texture) {
                            u8 wrapS = resolved.clampToEdge ? 0 : bind.wrapS;
                            u8 wrapT = resolved.clampToEdge ? 0 : bind.wrapT;
                            u8 minF = bind.minFilter;
                            u8 magF = bind.magFilter;
                            f32 lodBias = bind.lodBias;
                            rainfall::render::efb::applyTexSamplerPolicy(
                                0, bind.width, 0, bind.lodBias, bind.minFilter, bind.magFilter,
                                &lodBias, &minF, &magF);
                            f32 maxLOD = (bind.maxLODFloat > 0.0f) ? bind.maxLODFloat : (f32)bind.maxLOD;
                            samplerId = rfGLSamplerGetOrCreateInternal(
                                wrapS, wrapT, minF, magF,
                                bind.minLOD, maxLOD,
                                lodBias, bind.maxAniso);
                        }
                    }

                    if (s_flushCurrentTextureUnit != (int)t) {
                        glActiveTexture(GL_TEXTURE0 + t);
                        s_flushCurrentTextureUnit = (int)t;
                    }
                    const bool textureChanged = (s_flushBoundTextures[t] != texId);
                    if (textureChanged) {
                        glBindTexture(GL_TEXTURE_2D, texId);
                        s_flushBoundTextures[t] = texId;
                    }
                    if (s_flushBoundSamplers[t] != samplerId) {
                        glBindSampler(t, (GLuint)samplerId);
                        s_flushBoundSamplers[t] = samplerId;
                    }
                    s_flushTexBindings[t] = cmdBindings[t];
                }
                for (u8 t = numToBind; t < 8; t++) {
                    s_flushBoundTextures[t] = 0;
                    s_flushBoundSamplers[t] = 0;
                    memset(&s_flushTexBindings[t], 0, sizeof(s_flushTexBindings[t]));
                }
                lastNumTexBindings = numToBind;
                lastTexBindingsOffset = cmd.texBindingsOffset;
                texBindingsSet = true;
#if RAINFALL_DEV_MODE
                rfDevStatsRecordTextureSwitch();
#endif
            }
        }

        if (hasShaderPipeline && (cmd.flags & RF_DRAW_FLAG_SCENE_DEPTH) && s_blackTexture) {
            GLuint sceneDepth = rfGLDrawSamplesSceneDepth(cmd) ? rfGLGetSceneDepthSnapshot() : 0;
            GLuint farDepth = reversedDepth ? s_blackTexture : s_whiteTexture;
            GLuint bgCopy = 0;
            if (const void* bgDest = rainfall::gx::GetEfbCopyFallback())
                bgCopy = (GLuint)gl_efbLookup(bgDest, 0, 0);
            glActiveTexture(GL_TEXTURE0 + kBindSceneDepthTexture);
            glBindTexture(GL_TEXTURE_2D, sceneDepth ? sceneDepth : farDepth);
            glBindSampler(kBindSceneDepthTexture, s_defaultSampler);
            glActiveTexture(GL_TEXTURE0 + kBindBgCopyTexture);
            glBindTexture(GL_TEXTURE_2D, bgCopy ? bgCopy : s_blackTexture);
            glBindSampler(kBindBgCopyTexture, s_bgCopySampler ? s_bgCopySampler : s_defaultSampler);
            s_flushCurrentTextureUnit = (int)kBindBgCopyTexture;
        }

        if (cmd.indexCount > 0) {
            glDrawElementsInstanced(pipeline->primitiveType, (GLsizei)cmd.indexCount,
                                    GL_UNSIGNED_INT, (const void*)(uintptr_t)cmd.indexOffset,
                                    (GLsizei)instanceCount);
        } else {
            const GLint firstVertex = (GLint)(cmd.vertexOffset / RF_GPU_FIXED_VERTEX_STRIDE);
            glDrawArraysInstanced(pipeline->primitiveType, firstVertex, (GLsizei)cmd.vertexCount,
                                  (GLsizei)instanceCount);
        }

        i += cmdSpan;
    }

    s_flushNumTexBindings = lastNumTexBindings;
    s_flushTexBindingsOffset = lastTexBindingsOffset;
    s_flushTexCacheValid = texBindingsSet;

    rfGLReplaceStreamFence(&s_drawUniformStream);
    rfGLReplaceStreamFence(&s_stateUniformStream);
    rfGLReplaceStreamFence(&s_boneUniformStream);
    rfGLReplaceStreamFence(&s_fragUniformStream);
    rfGLReplaceStreamFence(&s_fragPaletteUniformStream);

    glDisable(GL_SCISSOR_TEST);
}

void RFBackendGL::flushDrawCommands(RFGPUFrameData*) {}
void RFBackendGL::flushDrawCommandRange(RFGPUFrameData*,
                                        u32, u32) {}
