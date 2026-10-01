#ifdef __3DS__

#include "backend_c3d_internal.h"

#define RF_CTRU_COMPAT_CITRO3D
#include <rainfall/platform/ctru_compat.h>

#include <stdio.h>
#include <string.h>

extern "C" const u8 vshader_basic_shbin[];
extern "C" const u8 vshader_basic_shbin_end[];
extern "C" const u8 vshader_skinned_shbin[];
extern "C" const u8 vshader_skinned_shbin_end[];

static RFC3DShaderProgram s_basicProgram   = {};
static RFC3DShaderProgram s_skinnedProgram = {};

static bool rfC3DLoadProgram(RFC3DShaderProgram* prog,
                             const u8* shbin, const u8* shbinEnd,
                             u8 maxLights,
                             const char* debugName) {
    const u32 shbinSize = (u32)(shbinEnd - shbin);

    prog->dvlb = DVLB_ParseFile((__ctru_u32*)const_cast<u8*>(shbin), shbinSize);
    if (!prog->dvlb) {
        fprintf(stderr, "[rfc3d] DVLB_ParseFile failed for %s\n", debugName);
        return false;
    }

    shaderProgramInit(&prog->program);
    shaderProgramSetVsh(&prog->program, &prog->dvlb->DVLE[0]);

    prog->locProjection = shaderInstanceGetUniformLocation(prog->program.vertexShader, "proj");
    prog->locModelView  = shaderInstanceGetUniformLocation(prog->program.vertexShader, "mv");
    prog->locUvScale    = shaderInstanceGetUniformLocation(prog->program.vertexShader, "uvScale0");
    prog->locUvScale1   = shaderInstanceGetUniformLocation(prog->program.vertexShader, "uvScale1");
    prog->locBones      = shaderInstanceGetUniformLocation(prog->program.vertexShader, "bone");
    prog->locMatCol     = shaderInstanceGetUniformLocation(prog->program.vertexShader, "u_matCol");
    prog->locAmbCol     = shaderInstanceGetUniformLocation(prog->program.vertexShader, "u_ambCol");
    prog->locCfgA       = shaderInstanceGetUniformLocation(prog->program.vertexShader, "cfgA");
    prog->locCfgB       = shaderInstanceGetUniformLocation(prog->program.vertexShader, "cfgB");
    prog->locCfgC       = shaderInstanceGetUniformLocation(prog->program.vertexShader, "cfgC");
    prog->locLights     = shaderInstanceGetUniformLocation(prog->program.vertexShader, "light");
    prog->locTexGen     = shaderInstanceGetUniformLocation(prog->program.vertexShader, "texgen");
    prog->locTgCfg      = shaderInstanceGetUniformLocation(prog->program.vertexShader, "tgCfg");
    prog->locFogOn      = shaderInstanceGetUniformLocation(prog->program.vertexShader, "fogOn");
    prog->locLightOn    = shaderInstanceGetUniformLocation(prog->program.vertexShader, "lightOn");
    prog->locTg1On      = shaderInstanceGetUniformLocation(prog->program.vertexShader, "tg1On");
    prog->locTg2On      = shaderInstanceGetUniformLocation(prog->program.vertexShader, "tg2On");
    prog->locLightLoop  = shaderInstanceGetUniformLocation(prog->program.vertexShader, "lightLoop");
    prog->maxLights     = maxLights;
    prog->valid = true;
    return true;
}

static void rfC3DUnloadProgram(RFC3DShaderProgram* prog) {
    if (!prog->valid) return;
    shaderProgramFree(&prog->program);
    if (prog->dvlb) {
        DVLB_Free(prog->dvlb);
    }
    memset(prog, 0, sizeof(*prog));
}

bool rfC3DShaderProgramsInit(void) {
    if (!rfC3DLoadProgram(&s_basicProgram, vshader_basic_shbin,
                          vshader_basic_shbin_end, 8, "vshader_basic")) {
        return false;
    }
    if (!rfC3DLoadProgram(&s_skinnedProgram, vshader_skinned_shbin,
                          vshader_skinned_shbin_end, 3, "vshader_skinned")) {
        rfC3DUnloadProgram(&s_basicProgram);
        return false;
    }
    return true;
}

void rfC3DShaderProgramsShutdown(void) {
    rfC3DUnloadProgram(&s_skinnedProgram);
    rfC3DUnloadProgram(&s_basicProgram);
}

RFC3DShaderProgram* rfC3DGetBasicProgram(void) {
    return s_basicProgram.valid ? &s_basicProgram : nullptr;
}

RFC3DShaderProgram* rfC3DGetSkinnedProgram(void) {
    return s_skinnedProgram.valid ? &s_skinnedProgram : nullptr;
}

#endif
