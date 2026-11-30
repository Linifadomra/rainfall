#ifdef RF_POST_PROCESSING

#include "post_process_sdl3_internal.h"
#include "rainfall/render/rf/post_process.h"
#include "rainfall/render/common/shader_gen_common.h"
#include "rainfall/render/gpu/gpu_pipeline.h"
#include "rainfall/log.h"
#include <SDL3/SDL_gpu.h>
#include <cstdio>
#include <cstring>
#include <string>

namespace rainfall::postprocess {
const u8* getSlotUniforms(u32 idx);
u32       getSlotUniformSize(u32 idx);
bool      slotIsActive(u32 idx);
u32       getActiveCount();
} // namespace rainfall::postprocess


namespace rainfall::postprocess {
struct SDLSlot {
    SDL_GPUShader*           vs       = nullptr;
    SDL_GPUShader*           fs       = nullptr;
    SDL_GPUGraphicsPipeline* pipeline = nullptr;
    u32                      flags    = 0;
};
} // namespace rainfall::postprocess

namespace rainfall::postprocess {
static SDL_GPUDevice*       s_ppDevice    = nullptr;
static SDL_GPUTextureFormat s_ppColorFmt  = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
static SDL_GPUTexture*      s_ppPingPong  = nullptr;
static u32                  s_ppWidth     = 0;
static u32                  s_ppHeight    = 0;
static SDL_GPUSampler*      s_ppSampler   = nullptr;
static SDL_GPUSampler*      s_ppDepthSampler = nullptr;
static SDL_GPUTexture*      s_ppDepthTex  = nullptr;
static bool                 s_ppDepthSampleable = false;
static rainfall::postprocess::SDLSlot          s_sdlSlots[rainfall::postprocess::kMaxEffects];
} // namespace rainfall::postprocess



namespace rainfall::postprocess {
void sdl3Init(SDL_GPUDevice* device, SDL_GPUTextureFormat colorFmt) {
    s_ppDevice   = device;
    s_ppColorFmt = colorFmt;

    SDL_GPUSamplerCreateInfo sci = {};
    sci.min_filter     = SDL_GPU_FILTER_LINEAR;
    sci.mag_filter     = SDL_GPU_FILTER_LINEAR;
    sci.mipmap_mode    = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    sci.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sci.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sci.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    s_ppSampler = SDL_CreateGPUSampler(s_ppDevice, &sci);

    SDL_GPUSamplerCreateInfo dsci = {};
    dsci.min_filter     = SDL_GPU_FILTER_NEAREST;
    dsci.mag_filter     = SDL_GPU_FILTER_NEAREST;
    dsci.mipmap_mode    = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    dsci.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    dsci.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    dsci.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    s_ppDepthSampler = SDL_CreateGPUSampler(s_ppDevice, &dsci);
}

void sdl3Shutdown() {
    for (u32 i = 0; i < kMaxEffects; i++)
        rainfall::postprocess::sdl3UnregisterEffect(i);

    if (s_ppPingPong) {
        SDL_ReleaseGPUTexture(s_ppDevice, s_ppPingPong);
        s_ppPingPong = nullptr;
    }
    if (s_ppSampler) {
        SDL_ReleaseGPUSampler(s_ppDevice, s_ppSampler);
        s_ppSampler = nullptr;
    }
    if (s_ppDepthSampler) {
        SDL_ReleaseGPUSampler(s_ppDevice, s_ppDepthSampler);
        s_ppDepthSampler = nullptr;
    }
    s_ppDepthTex = nullptr;
    s_ppDevice   = nullptr;
    s_ppWidth    = 0;
    s_ppHeight   = 0;
}

void sdl3SetDepthTexture(SDL_GPUTexture* depthTex, bool isSampleable) {
    s_ppDepthTex = depthTex;
    s_ppDepthSampleable = isSampleable;
}

bool sdl3RegisterEffect(u32 idx, const char* hlslSource, u32 uniformDataSize, u32 flags) {
    if (!s_ppDevice || idx >= kMaxEffects || !hlslSource) return false;

    SDLSlot& slot = s_sdlSlots[idx];
    slot.flags = flags;

    u32 numUniformBuffers = (uniformDataSize > 0) ? 1 : 0;
    u32 numSamplers = (flags & kFlagNeedsDepth) ? 2 : 1;

    std::string ppVSSource = rainfall::shader::postProcessVertex(true);
    slot.vs = rainfall::gpu::compileShaderFromHLSL(s_ppDevice, ppVSSource.c_str(),
                                          "VSMain", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
    slot.fs = rainfall::gpu::compileShaderFromHLSL(s_ppDevice, hlslSource,
                                          "PSMain", SDL_GPU_SHADERSTAGE_FRAGMENT,
                                          numUniformBuffers, numSamplers);

    if (!slot.vs || !slot.fs) {
        rainfall::logging::error("postfx", "shader compile failed for slot %u", idx);
        rainfall::postprocess::sdl3UnregisterEffect(idx);
        return false;
    }

    SDL_GPUColorTargetDescription ctd = {};
    ctd.format = s_ppColorFmt;

    SDL_GPUGraphicsPipelineCreateInfo pci = {};
    pci.vertex_shader   = slot.vs;
    pci.fragment_shader = slot.fs;
    pci.primitive_type  = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.target_info.num_color_targets         = 1;
    pci.target_info.color_target_descriptions = &ctd;
    pci.target_info.has_depth_stencil_target  = false;
    pci.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;

    slot.pipeline = SDL_CreateGPUGraphicsPipeline(s_ppDevice, &pci);
    if (!slot.pipeline) {
        rainfall::logging::error("postfx", "pipeline creation failed for slot %u: %s", idx, SDL_GetError());
        rainfall::postprocess::sdl3UnregisterEffect(idx);
        return false;
    }

    return true;
}

void sdl3UnregisterEffect(u32 idx) {
    if (idx >= kMaxEffects || !s_ppDevice) return;
    SDLSlot& slot = s_sdlSlots[idx];
    if (slot.pipeline) { SDL_ReleaseGPUGraphicsPipeline(s_ppDevice, slot.pipeline); slot.pipeline = nullptr; }
    if (slot.vs)       { SDL_ReleaseGPUShader(s_ppDevice, slot.vs); slot.vs = nullptr; }
    if (slot.fs)       { SDL_ReleaseGPUShader(s_ppDevice, slot.fs); slot.fs = nullptr; }
    slot.flags = 0;
}

bool sdl3Execute(SDL_GPUCommandBuffer* cmdBuf,
                               SDL_GPUTexture* src,
                               u32 renderW, u32 renderH,
                               SDL_GPUTexture** outTex)
{
    if (rainfall::postprocess::getActiveCount() == 0) {
        *outTex = src;
        return false;
    }

    if (!s_ppPingPong || s_ppWidth != renderW || s_ppHeight != renderH) {
        if (s_ppPingPong) SDL_ReleaseGPUTexture(s_ppDevice, s_ppPingPong);
        SDL_GPUTextureCreateInfo ci = {};
        ci.type                 = SDL_GPU_TEXTURETYPE_2D;
        ci.format               = s_ppColorFmt;
        ci.width                = renderW;
        ci.height               = renderH;
        ci.layer_count_or_depth = 1;
        ci.num_levels           = 1;
        ci.sample_count         = SDL_GPU_SAMPLECOUNT_1;
        ci.usage                = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        s_ppPingPong = SDL_CreateGPUTexture(s_ppDevice, &ci);
        s_ppWidth    = renderW;
        s_ppHeight   = renderH;
        if (!s_ppPingPong) {
            *outTex = src;
            return false;
        }
    }

    SDL_GPUTexture* readTex  = src;
    SDL_GPUTexture* writeTex = s_ppPingPong;

    for (u32 i = 0; i < kMaxEffects; i++) {
        if (!rainfall::postprocess::slotIsActive(i)) continue;
        SDLSlot& slot = s_sdlSlots[i];
        if (!slot.pipeline) continue;

        bool needsDepth = (slot.flags & kFlagNeedsDepth) && s_ppDepthTex && s_ppDepthSampleable;

        SDL_GPUColorTargetInfo ct = {};
        ct.texture  = writeTex;
        ct.load_op  = SDL_GPU_LOADOP_DONT_CARE;
        ct.store_op = SDL_GPU_STOREOP_STORE;

        SDL_GPURenderPass* rp = SDL_BeginGPURenderPass(cmdBuf, &ct, 1, nullptr);
        if (!rp) continue;

        SDL_BindGPUGraphicsPipeline(rp, slot.pipeline);

        if (needsDepth) {
            SDL_GPUTextureSamplerBinding tsb[2] = {
                { readTex,     s_ppSampler      },
                { s_ppDepthTex, s_ppDepthSampler },
            };
            SDL_BindGPUFragmentSamplers(rp, 0, tsb, 2);
        } else {
            SDL_GPUTextureSamplerBinding tsb = { readTex, s_ppSampler };
            SDL_BindGPUFragmentSamplers(rp, 0, &tsb, 1);
        }

        u32 uSize = rainfall::postprocess::getSlotUniformSize(i);
        if (uSize > 0)
            SDL_PushGPUFragmentUniformData(cmdBuf, 0, rainfall::postprocess::getSlotUniforms(i), uSize);

        SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
        SDL_EndGPURenderPass(rp);

        SDL_GPUTexture* tmp = readTex;
        readTex  = writeTex;
        writeTex = tmp;
    }

    *outTex = readTex;
    return true;
}

void sdl3OnResize(u32 newW, u32 newH) {
    (void)newW; (void)newH;
    if (s_ppPingPong) {
        SDL_ReleaseGPUTexture(s_ppDevice, s_ppPingPong);
        s_ppPingPong = nullptr;
        s_ppWidth    = 0;
        s_ppHeight   = 0;
    }
}
} // namespace rainfall::postprocess


#endif
