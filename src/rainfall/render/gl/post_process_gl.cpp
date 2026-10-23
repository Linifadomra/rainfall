#ifdef RF_POST_PROCESSING

#include "post_process_gl_internal.h"
#include "rainfall/render/rf/post_process.h"
#include "rainfall/log.h"

#include <SDL3_shadercross/SDL_shadercross.h>
#include "spirv_glsl.hpp"
#include "spirv_cross_error_handling.hpp"
#ifdef __vita__
#include <vitaGL.h>
#else
#include <glad/glad.h>
#endif

#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

extern "C" const u8* rfPostProcessGetSlotUniforms(u32 idx);
extern "C" u32       rfPostProcessGetSlotUniformSize(u32 idx);
extern "C" bool      rfPostProcessSlotIsActive(u32 idx);
extern "C" u32       rfPostProcessGetActiveCount(void);

struct RFPPGLSlot {
    GLuint      program = 0;
    u32         flags = 0;
    u32         uniformDataSize = 0;
    std::string hlslSource;
    bool        registered = false;
    bool        compileFailed = false;
    GLint       flattenedUniformLoc = -1;
    u32         flattenedVec4Count = 0;
};

static RFPPGLSlot s_glSlots[RF_PP_MAX_EFFECTS];
static GLuint     s_ppVao         = 0;
static GLuint     s_ppUbo         = 0;
static GLuint     s_ppFbo         = 0;
static GLuint     s_ppPingPongTex = 0;
static u32        s_ppWidth       = 0;
static u32        s_ppHeight      = 0;

static const char* s_ppVSSource =
    "struct VSOut {\n"
    "    float4 pos : SV_Position;\n"
    "    float2 uv  : TEXCOORD0;\n"
    "};\n"
    "VSOut VSMain(uint id : SV_VertexID) {\n"
    "    VSOut o;\n"
    "    float2 uv = float2((id << 1) & 2, id & 2);\n"
    "    o.pos = float4(uv * 2.0 - 1.0, 0.0, 1.0);\n"
    "    o.uv  = uv;\n"
    "    return o;\n"
    "}\n";

static bool ensureShaderCross(void) {
    static bool s_ready = false;
    if (!s_ready) {
        if (!SDL_ShaderCross_Init()) {
            RF_ERROR("gl", "[RF PP GL] Failed to initialize SDL_ShaderCross: %s", SDL_GetError());
            return false;
        }
        s_ready = true;
    }
    return s_ready;
}

static void fetchShaderInfoLog(GLuint sh, std::vector<char>& out) {
    GLint len = 0;
    glGetShaderiv(sh, GL_INFO_LOG_LENGTH, &len);
    if (len < 1) len = 1;
    out.assign((size_t)len + 1, '\0');
    GLsizei written = 0;
    glGetShaderInfoLog(sh, len, &written, out.data());
    if (written < 0) written = 0;
    if ((size_t)written >= out.size()) written = (GLsizei)(out.size() - 1);
    out[(size_t)written] = '\0';
}

static void fetchProgramInfoLog(GLuint prog, std::vector<char>& out) {
    GLint len = 0;
    glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
    if (len < 1) len = 1;
    out.assign((size_t)len + 1, '\0');
    GLsizei written = 0;
    glGetProgramInfoLog(prog, len, &written, out.data());
    if (written < 0) written = 0;
    if ((size_t)written >= out.size()) written = (GLsizei)(out.size() - 1);
    out[(size_t)written] = '\0';
}

static GLuint compileStageGL(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        std::vector<char> log;
        fetchShaderInfoLog(sh, log);
        RF_ERROR("gl", "[RF PP GL] Shader compile error:\n%.*s\nSource:\n%s",
                 (int)strlen(log.data()), log.data(), src ? src : "");
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static bool compileSlotProgramImpl(u32 idx) {
    RFPPGLSlot& slot = s_glSlots[idx];
    if (!ensureShaderCross()) return false;

    SDL_ShaderCross_HLSL_Info vsInfo = {};
    vsInfo.source = s_ppVSSource;
    vsInfo.entrypoint = "VSMain";
    vsInfo.shader_stage = SDL_SHADERCROSS_SHADERSTAGE_VERTEX;
    size_t vsSpirvSize = 0;
    void* vsSpirv = SDL_ShaderCross_CompileSPIRVFromHLSL(&vsInfo, &vsSpirvSize);
    if (!vsSpirv) {
        RF_ERROR("gl", "[RF PP GL] Failed to compile vertex shader HLSL to SPIR-V");
        return false;
    }

    std::string vsGLSL;
    try {
        spirv_cross::CompilerGLSL vsCompiler(reinterpret_cast<const uint32_t*>(vsSpirv), vsSpirvSize / sizeof(uint32_t));
        spirv_cross::CompilerGLSL::Options vsOpts;
        vsOpts.version = 330;
        vsOpts.es = false;
        vsOpts.enable_420pack_extension = false;
        vsCompiler.set_common_options(vsOpts);
        vsGLSL = vsCompiler.compile();
    } catch (const std::exception& e) {
        RF_ERROR("gl", "[RF PP GL] SPIRV-Cross VS error: %s", e.what());
        SDL_free(vsSpirv);
        return false;
    }
    SDL_free(vsSpirv);

    SDL_ShaderCross_HLSL_Info fsInfo = {};
    fsInfo.source = slot.hlslSource.c_str();
    fsInfo.entrypoint = "PSMain";
    fsInfo.shader_stage = SDL_SHADERCROSS_SHADERSTAGE_FRAGMENT;
    size_t fsSpirvSize = 0;
    void* fsSpirv = SDL_ShaderCross_CompileSPIRVFromHLSL(&fsInfo, &fsSpirvSize);
    if (!fsSpirv) {
        RF_ERROR("gl", "[RF PP GL] Failed to compile fragment shader HLSL to SPIR-V for slot %u", idx);
        return false;
    }

    std::string fsGLSL;
    std::vector<std::pair<std::string, uint32_t>> samplerBindings;
    std::vector<std::string> uboNames;
    std::string flattenedName;
    u32         flattenedVec4Count = 0;

    auto buildFragmentGLSL = [&](bool flattenBlocks) {
        fsGLSL.clear();
        samplerBindings.clear();
        uboNames.clear();
        flattenedName.clear();
        flattenedVec4Count = 0;

        spirv_cross::CompilerGLSL fsCompiler(reinterpret_cast<const uint32_t*>(fsSpirv), fsSpirvSize / sizeof(uint32_t));
        spirv_cross::CompilerGLSL::Options fsOpts;
        fsOpts.version = 330;
        fsOpts.es = false;
        fsOpts.enable_420pack_extension = false;
        fsCompiler.set_common_options(fsOpts);
        fsCompiler.build_combined_image_samplers();

        auto resources = fsCompiler.get_shader_resources();
        if (flattenBlocks) {
            for (auto& ub : resources.uniform_buffers) {
                fsCompiler.flatten_buffer_block(ub.id);
            }
        }

        fsGLSL = fsCompiler.compile();

        for (auto& remap : fsCompiler.get_combined_image_samplers()) {
            std::string name = fsCompiler.get_name(remap.combined_id);
            uint32_t binding = fsCompiler.get_decoration(remap.image_id, spv::DecorationBinding);
            samplerBindings.push_back({name, binding});
        }

        for (auto& ub : resources.uniform_buffers) {
            std::string typeName = fsCompiler.get_name(ub.base_type_id);
            if (flattenBlocks) {
                if (typeName.empty()) continue;
                if (!flattenedName.empty()) continue;
                flattenedName = typeName;
                size_t declared = fsCompiler.get_declared_struct_size(fsCompiler.get_type(ub.base_type_id));
                flattenedVec4Count = (u32)((declared + 15) / 16);
            } else {
                std::string ubName = fsCompiler.get_name(ub.id);
                if (ubName.empty()) {
                    ubName = typeName;
                }
                if (!ubName.empty()) {
                    uboNames.push_back(ubName);
                }
            }
        }
    };

    bool flattenedUniforms = false;
    try {
        buildFragmentGLSL(false);
    } catch (const spirv_cross::CompilerError& e) {
        RF_WARN("gl", "[RF PP GL] SPIRV-Cross FS block layout failed (%s), retrying with flattened uniform blocks", e.what());
        try {
            buildFragmentGLSL(true);
            flattenedUniforms = true;
        } catch (const std::exception& e2) {
            RF_ERROR("gl", "[RF PP GL] SPIRV-Cross FS error after flattening: %s", e2.what());
            SDL_free(fsSpirv);
            return false;
        }
    } catch (const std::exception& e) {
        RF_ERROR("gl", "[RF PP GL] SPIRV-Cross FS error: %s", e.what());
        SDL_free(fsSpirv);
        return false;
    }
    SDL_free(fsSpirv);

    GLuint vs = compileStageGL(GL_VERTEX_SHADER, vsGLSL.c_str());
    GLuint fs = compileStageGL(GL_FRAGMENT_SHADER, fsGLSL.c_str());
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        std::vector<char> log;
        fetchProgramInfoLog(prog, log);
        RF_ERROR("gl", "[RF PP GL] Program link error:\n%.*s", (int)strlen(log.data()), log.data());
        glDeleteProgram(prog);
        return false;
    }

    glUseProgram(prog);
    for (auto& sb : samplerBindings) {
        GLint loc = glGetUniformLocation(prog, sb.first.c_str());
        if (loc >= 0) {
            glUniform1i(loc, (GLint)sb.second);
        }
    }
    for (auto& uboName : uboNames) {
        GLuint blockIdx = glGetUniformBlockIndex(prog, uboName.c_str());
        if (blockIdx != GL_INVALID_INDEX) {
            glUniformBlockBinding(prog, blockIdx, 0);
        }
    }

    slot.flattenedUniformLoc = -1;
    slot.flattenedVec4Count = 0;
    if (flattenedUniforms && !flattenedName.empty() && flattenedVec4Count > 0) {
        GLint loc = glGetUniformLocation(prog, flattenedName.c_str());
        if (loc < 0) {
            std::string indexed = flattenedName + "[0]";
            loc = glGetUniformLocation(prog, indexed.c_str());
        }
        if (loc < 0) {
            RF_WARN("gl", "[RF PP GL] Flattened uniform '%s' not found in linked program for slot %u", flattenedName.c_str(), idx);
        } else {
            slot.flattenedUniformLoc = loc;
            slot.flattenedVec4Count = flattenedVec4Count;
        }
    }
    glUseProgram(0);

    slot.program = prog;
    return true;
}

static bool compileSlotProgram(u32 idx) {
    RFPPGLSlot& slot = s_glSlots[idx];
    if (slot.program != 0) return true;
    if (slot.compileFailed) return false;
    if (!slot.registered || slot.hlslSource.empty()) return false;
    if (!compileSlotProgramImpl(idx)) {
        slot.compileFailed = true;
        return false;
    }
    return true;
}

void rfPostProcessGLInit(void) {
    if (!s_ppVao) {
        glGenVertexArrays(1, &s_ppVao);
    }
    if (!s_ppUbo) {
        glGenBuffers(1, &s_ppUbo);
        glBindBuffer(GL_UNIFORM_BUFFER, s_ppUbo);
        glBufferData(GL_UNIFORM_BUFFER, RF_PP_MAX_UNIFORM_SIZE, nullptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_UNIFORM_BUFFER, 0);
    }
    if (!s_ppFbo) {
        glGenFramebuffers(1, &s_ppFbo);
    }

    for (u32 i = 0; i < RF_PP_MAX_EFFECTS; i++) {
        if (s_glSlots[i].registered && s_glSlots[i].program == 0 && !s_glSlots[i].compileFailed) {
            compileSlotProgram(i);
        }
    }
}

void rfPostProcessGLShutdown(void) {
    for (u32 i = 0; i < RF_PP_MAX_EFFECTS; i++) {
        rfPostProcessGLUnregisterEffect(i);
    }

    if (s_ppPingPongTex) {
        glDeleteTextures(1, &s_ppPingPongTex);
        s_ppPingPongTex = 0;
    }
    if (s_ppFbo) {
        glDeleteFramebuffers(1, &s_ppFbo);
        s_ppFbo = 0;
    }
    if (s_ppUbo) {
        glDeleteBuffers(1, &s_ppUbo);
        s_ppUbo = 0;
    }
    if (s_ppVao) {
        glDeleteVertexArrays(1, &s_ppVao);
        s_ppVao = 0;
    }
    s_ppWidth = 0;
    s_ppHeight = 0;
}

bool rfPostProcessGLRegisterEffect(u32 idx, const char* hlslSource, u32 uniformDataSize, u32 flags) {
    if (idx >= RF_PP_MAX_EFFECTS || !hlslSource) return false;

    RFPPGLSlot& slot = s_glSlots[idx];
    slot.flags = flags;
    slot.uniformDataSize = uniformDataSize;
    slot.hlslSource = hlslSource;
    slot.registered = true;
    slot.compileFailed = false;

    if (!compileSlotProgram(idx)) {
        rfPostProcessGLUnregisterEffect(idx);
        return false;
    }
    return true;
}

void rfPostProcessGLUnregisterEffect(u32 idx) {
    if (idx >= RF_PP_MAX_EFFECTS) return;
    RFPPGLSlot& slot = s_glSlots[idx];
    if (slot.program) {
        glDeleteProgram(slot.program);
        slot.program = 0;
    }
    slot.flags = 0;
    slot.uniformDataSize = 0;
    slot.hlslSource.clear();
    slot.registered = false;
    slot.compileFailed = false;
    slot.flattenedUniformLoc = -1;
    slot.flattenedVec4Count = 0;
}

void rfPostProcessGLOnResize(u32 newW, u32 newH) {
    (void)newW; (void)newH;
    if (s_ppPingPongTex) {
        glDeleteTextures(1, &s_ppPingPongTex);
        s_ppPingPongTex = 0;
        s_ppWidth = 0;
        s_ppHeight = 0;
    }
}

bool rfPostProcessGLExecute(GLuint resolveColorTex,
                            GLuint resolveDepthTex,
                            u32 renderW, u32 renderH,
                            GLuint* outColorTex)
{
    if (rfPostProcessGetActiveCount() == 0) {
        *outColorTex = resolveColorTex;
        return false;
    }

    rfPostProcessGLInit();

    if (!s_ppPingPongTex || s_ppWidth != renderW || s_ppHeight != renderH) {
        if (s_ppPingPongTex) {
            glDeleteTextures(1, &s_ppPingPongTex);
            s_ppPingPongTex = 0;
        }
        glGenTextures(1, &s_ppPingPongTex);
        glBindTexture(GL_TEXTURE_2D, s_ppPingPongTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8,
                     renderW, renderH, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);

        s_ppWidth = renderW;
        s_ppHeight = renderH;
    }

    GLuint readTex = resolveColorTex;
    GLuint writeTex = s_ppPingPongTex;

    glBindFramebuffer(GL_FRAMEBUFFER, s_ppFbo);
    glBindVertexArray(s_ppVao);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(0, 0, renderW, renderH);

    for (u32 i = 0; i < RF_PP_MAX_EFFECTS; i++) {
        if (!rfPostProcessSlotIsActive(i)) continue;
        RFPPGLSlot& slot = s_glSlots[i];
        if (!slot.registered) continue;
        if (slot.program == 0) {
            if (slot.compileFailed) continue;
            if (!compileSlotProgram(i)) continue;
        }

        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, writeTex, 0);

        glUseProgram(slot.program);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, readTex);

        bool needsDepth = (slot.flags & RF_PP_FLAG_NEEDS_DEPTH) && (resolveDepthTex != 0);
        if (needsDepth) {
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, resolveDepthTex);
        }

        u32 uSize = rfPostProcessGetSlotUniformSize(i);
        if (uSize > (u32)RF_PP_MAX_UNIFORM_SIZE) uSize = (u32)RF_PP_MAX_UNIFORM_SIZE;
        const u8* uData = rfPostProcessGetSlotUniforms(i);
        if (slot.flattenedUniformLoc >= 0) {
            float packed[RF_PP_MAX_UNIFORM_SIZE / sizeof(float)] = {};
            if (uSize > 0 && uData) {
                memcpy(packed, uData, uSize);
            }
            u32 vec4Count = slot.flattenedVec4Count;
            if (vec4Count > (u32)(RF_PP_MAX_UNIFORM_SIZE / 16)) vec4Count = (u32)(RF_PP_MAX_UNIFORM_SIZE / 16);
            if (vec4Count > 0) {
                glUniform4fv(slot.flattenedUniformLoc, (GLsizei)vec4Count, packed);
            }
        } else if (uSize > 0 && s_ppUbo && uData) {
            glBindBuffer(GL_UNIFORM_BUFFER, s_ppUbo);
            glBufferSubData(GL_UNIFORM_BUFFER, 0, uSize, uData);
            glBindBufferBase(GL_UNIFORM_BUFFER, 0, s_ppUbo);
        }

        glDrawArrays(GL_TRIANGLES, 0, 3);

        GLuint tmp = readTex;
        readTex = writeTex;
        writeTex = tmp;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glUseProgram(0);
    glBindVertexArray(0);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);

    *outColorTex = readTex;
    return true;
}

#endif
