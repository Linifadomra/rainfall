#include "rainfall/render/rf/splash.h"
#include "rainfall/render/gpu/gpu_pipeline.h"

#include <SDL3/SDL.h>
#include "gpu_track_sdl.h"
#include <cstring>
#include <cstdlib>
#include <cmath>

namespace rainfall::gpu {
void shaderPrecompile();
} // namespace rainfall::gpu


#if HAS_SDL3_GPU

namespace rainfall {
struct SplashVertex {
    f32 px, py, u, v, alpha;
};
} // namespace rainfall

#define SPLASH_STRIDE    20
#define SPLASH_MAX_DROPS 600

namespace rainfall::splash {
static const char s_splashVS[] = R"(
cbuffer Uniforms : register(b0, space1) {
    float4 u_params;
};
struct VSIn  { float2 pos : TEXCOORD0; float2 uv : TEXCOORD1; float alpha : TEXCOORD2; };
struct VSOut { float4 position : SV_Position; float2 uv : TEXCOORD0; float alpha : TEXCOORD1; };
VSOut main(VSIn i) {
    VSOut o;
    o.position = float4(i.pos.x / u_params.x, i.pos.y, 0.0, 1.0);
    o.uv = i.uv;
    o.alpha = i.alpha * u_params.z;
    return o;
}
)";

static const char s_rainFS[] = R"(
struct PSIn { float4 position : SV_Position; float2 uv : TEXCOORD0; float alpha : TEXCOORD1; };
float4 main(PSIn i) : SV_Target0 {
    float edge = smoothstep(0.0, 0.1, i.uv.y) * smoothstep(1.0, 0.6, i.uv.y);
    float side = smoothstep(0.0, 0.3, i.uv.x) * smoothstep(1.0, 0.7, i.uv.x);
    float a = edge * side * i.alpha;
    float3 col = lerp(float3(0.4, 0.5, 0.7), float3(0.7, 0.8, 1.0), i.alpha);
    return float4(col, a * 0.5);
}
)";

struct Drop {
    f32 x, y, vx, vy, w, h, alpha;
};

static void initDrops(Drop* d, u32 n, u32 seed) {
    u32 s = seed;
    #define R() (s = s * 1103515245 + 12345, ((s >> 16) & 0x7FFF) / 32767.0f)
    for (u32 i = 0; i < n; i++) {
        d[i].x     = (R() - 0.5f) * 3.6f;
        d[i].y     = 1.3f + R() * 1.5f;
        d[i].vx    = (R() - 0.5f) * 0.08f;
        d[i].vy    = -(1.2f + R() * 2.0f);
        d[i].w     = 0.003f + R() * 0.004f;
        d[i].h     = 0.03f + R() * 0.06f;
        d[i].alpha = 0.25f + R() * 0.75f;
    }
    #undef R
}

static u32 buildRainVerts(rainfall::SplashVertex* out, const Drop* d, u32 n, f32 t) {
    u32 vi = 0;
    for (u32 i = 0; i < n; i++) {
        f32 x = d[i].x + d[i].vx * t;
        f32 y = d[i].y + d[i].vy * t;
        y = fmodf(y + 1.4f, 3.6f);
        if (y < 0) y += 3.6f;
        y -= 1.4f;

        f32 hw = d[i].w, hh = d[i].h, a = d[i].alpha;
        f32 x0 = x - hw, x1 = x + hw, y0 = y - hh, y1 = y + hh;

        out[vi++] = { x0, y0, 0, 1, a };
        out[vi++] = { x1, y0, 1, 1, a };
        out[vi++] = { x1, y1, 1, 0, a };
        out[vi++] = { x0, y0, 0, 1, a };
        out[vi++] = { x1, y1, 1, 0, a };
        out[vi++] = { x0, y1, 0, 0, a };
    }
    return vi;
}
} // namespace rainfall::splash


rainfall::SplashConfig rainfall::splash::defaultConfig() {
    rainfall::SplashConfig c;
    memset(&c, 0, sizeof(c));
    c.durationSec = 3.0f;
    c.fadeInSec = 0.3f;
    c.fadeOutSec = 0.8f;
    c.raindropCount = 400;
    c.skipSplash = 0;
    c.precompileShaders = 1;
    return c;
}

rainfall::PerfResult rainfall::splash::run(SDL_GPUDevice* device, SDL_Window* window,
                                           const rainfall::SplashConfig* config) {
    rainfall::PerfResult result;
    memset(&result, 0, sizeof(result));
    if (!device || !window) return result;

    rainfall::SplashConfig cfg = config ? *config : rainfall::splash::defaultConfig();
    if (cfg.skipSplash) return result;
    if (cfg.raindropCount > SPLASH_MAX_DROPS) cfg.raindropCount = SPLASH_MAX_DROPS;
    if (cfg.raindropCount == 0) cfg.raindropCount = 400;

    if (cfg.precompileShaders) rainfall::gpu::shaderPrecompile();

    int winW = 0, winH = 0;
    SDL_GetWindowSize(window, &winW, &winH);
    if (winW <= 0 || winH <= 0) return result;
    f32 aspect = (f32)winW / (f32)winH;

    SDL_GPUTextureFormat swapFmt = SDL_GetGPUSwapchainTextureFormat(device, window);

    SDL_GPUShader* vs = rainfall::gpu::compileShaderFromHLSL(device, s_splashVS, "main",
                            SDL_GPU_SHADERSTAGE_VERTEX, 1, 0);
    SDL_GPUShader* fs = rainfall::gpu::compileShaderFromHLSL(device, s_rainFS, "main",
                            SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);
    if (!vs || !fs) {
        if (vs) SDL_ReleaseGPUShader(device, vs);
        if (fs) SDL_ReleaseGPUShader(device, fs);
        return result;
    }

    SDL_GPUColorTargetBlendState blend = {};
    blend.enable_blend = true;
    blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.color_blend_op = SDL_GPU_BLENDOP_ADD;
    blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    blend.color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G |
                              SDL_GPU_COLORCOMPONENT_B | SDL_GPU_COLORCOMPONENT_A;

    SDL_GPUColorTargetDescription ct = {};
    ct.format = swapFmt;
    ct.blend_state = blend;

    SDL_GPUGraphicsPipelineTargetInfo ti = {};
    ti.color_target_descriptions = &ct;
    ti.num_color_targets = 1;
    ti.has_depth_stencil_target = false;

    SDL_GPUVertexAttribute attrs[] = {
        { 0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0  },
        { 1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 8  },
        { 2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT,  16 },
    };
    SDL_GPUVertexBufferDescription vbd = {};
    vbd.slot = 0;
    vbd.pitch = SPLASH_STRIDE;
    vbd.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

    SDL_GPUVertexInputState vi = {};
    vi.vertex_buffer_descriptions = &vbd;
    vi.num_vertex_buffers = 1;
    vi.vertex_attributes = attrs;
    vi.num_vertex_attributes = 3;

    SDL_GPURasterizerState rast = {};
    rast.fill_mode = SDL_GPU_FILLMODE_FILL;
    rast.cull_mode = SDL_GPU_CULLMODE_NONE;

    SDL_GPUGraphicsPipelineCreateInfo pci = {};
    pci.vertex_shader = vs;
    pci.fragment_shader = fs;
    pci.vertex_input_state = vi;
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state = rast;
    pci.target_info = ti;
    SDL_GPUGraphicsPipeline* pipe = SDL_CreateGPUGraphicsPipeline(device, &pci);

    if (!pipe) {
        SDL_ReleaseGPUShader(device, vs);
        SDL_ReleaseGPUShader(device, fs);
        return result;
    }

    Drop drops[SPLASH_MAX_DROPS];
    initDrops(drops, cfg.raindropCount, 0x8A1F411u);

    u32 rainVertCount = cfg.raindropCount * 6;
    u32 totalBytes = rainVertCount * SPLASH_STRIDE;

    SDL_GPUBufferCreateInfo bci = {};
    bci.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    bci.size = totalBytes;
    SDL_GPUBuffer* vbuf = SDL_CreateGPUBuffer(device, &bci);

    SDL_GPUTransferBufferCreateInfo tci = {};
    tci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tci.size = totalBytes;
    SDL_GPUTransferBuffer* tbuf = SDL_CreateGPUTransferBuffer(device, &tci);

    if (!vbuf || !tbuf) {
        if (vbuf) SDL_ReleaseGPUBuffer(device, vbuf);
        if (tbuf) SDL_ReleaseGPUTransferBuffer(device, tbuf);
        SDL_ReleaseGPUGraphicsPipeline(device, pipe);
        SDL_ReleaseGPUShader(device, vs);
        SDL_ReleaseGPUShader(device, fs);
        return result;
    }

    u64 startTicks = SDL_GetPerformanceCounter();
    u64 freq = SDL_GetPerformanceFrequency();
    f32 totalTime = 0.0f;
    f32 maxFrameTime = 0.0f, frameTimeSum = 0.0f;
    u32 frameCount = 0;

    while (totalTime < cfg.durationSec) {
        u64 frameStart = SDL_GetPerformanceCounter();

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT || ev.type == SDL_EVENT_KEY_DOWN)
                goto done;
        }

        f32 alpha = 1.0f;
        if (totalTime < cfg.fadeInSec)
            alpha = totalTime / cfg.fadeInSec;
        else if (totalTime > cfg.durationSec - cfg.fadeOutSec)
            alpha = (cfg.durationSec - totalTime) / cfg.fadeOutSec;
        if (alpha < 0.0f) alpha = 0.0f;
        if (alpha > 1.0f) alpha = 1.0f;

        void* mapped = SDL_MapGPUTransferBuffer(device, tbuf, true);
        if (!mapped) break;
        buildRainVerts((rainfall::SplashVertex*)mapped, drops, cfg.raindropCount, totalTime);
        SDL_UnmapGPUTransferBuffer(device, tbuf);

        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
        if (!cmd) break;

        SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTransferBufferLocation src = {};
        src.transfer_buffer = tbuf;
        SDL_GPUBufferRegion dst = {};
        dst.buffer = vbuf;
        dst.size = totalBytes;
        SDL_UploadToGPUBuffer(cp, &src, &dst, false);
        SDL_EndGPUCopyPass(cp);

        SDL_GPUTexture* swapTex = nullptr;
        u32 sw, sh;
        if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window, &swapTex, &sw, &sh)) {
            SDL_SubmitGPUCommandBuffer(cmd);
            break;
        }
        if (!swapTex) {
            SDL_SubmitGPUCommandBuffer(cmd);
            totalTime = (f32)(SDL_GetPerformanceCounter() - startTicks) / (f32)freq;
            continue;
        }

        SDL_GPUColorTargetInfo cti = {};
        cti.texture = swapTex;
        cti.load_op = SDL_GPU_LOADOP_CLEAR;
        cti.store_op = SDL_GPU_STOREOP_STORE;
        cti.clear_color.r = 0.015f;
        cti.clear_color.g = 0.015f;
        cti.clear_color.b = 0.025f;
        cti.clear_color.a = 1.0f;

        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &cti, 1, nullptr);

        f32 uniforms[4] = { aspect, totalTime, alpha, 0.0f };

        SDL_BindGPUGraphicsPipeline(pass, pipe);
        SDL_GPUBufferBinding vbb = {};
        vbb.buffer = vbuf;
        SDL_BindGPUVertexBuffers(pass, 0, &vbb, 1);
        SDL_PushGPUVertexUniformData(cmd, 0, uniforms, sizeof(uniforms));
        SDL_DrawGPUPrimitives(pass, rainVertCount, 1, 0, 0);

        SDL_EndGPURenderPass(pass);
        SDL_SubmitGPUCommandBuffer(cmd);

        u64 frameEnd = SDL_GetPerformanceCounter();
        f32 frameMs = (f32)(frameEnd - frameStart) * 1000.0f / (f32)freq;
        frameTimeSum += frameMs;
        if (frameMs > maxFrameTime) maxFrameTime = frameMs;
        frameCount++;
        totalTime = (f32)(frameEnd - startTicks) / (f32)freq;
    }

done:
    SDL_ReleaseGPUBuffer(device, vbuf);
    SDL_ReleaseGPUTransferBuffer(device, tbuf);
    SDL_ReleaseGPUGraphicsPipeline(device, pipe);
    SDL_ReleaseGPUShader(device, vs);
    SDL_ReleaseGPUShader(device, fs);

    result.totalFrames = frameCount;
    result.maxFrameTimeMs = maxFrameTime;
    result.avgFrameTimeMs = (frameCount > 0) ? (frameTimeSum / (f32)frameCount) : 0.0f;

    if (result.avgFrameTimeMs < 8.0f)       result.suggestedScale = 3;
    else if (result.avgFrameTimeMs < 14.0f)  result.suggestedScale = 2;
    else                                      result.suggestedScale = 1;

    return result;
}

#else

rainfall::SplashConfig rainfall::splash::defaultConfig() {
    rainfall::SplashConfig c;
    memset(&c, 0, sizeof(c));
    c.skipSplash = 1;
    return c;
}

rainfall::PerfResult rainfall::splash::run(SDL_GPUDevice* device, SDL_Window* window,
                                           const rainfall::SplashConfig* config) {
    (void)device; (void)window; (void)config;
    rainfall::PerfResult r;
    memset(&r, 0, sizeof(r));
    return r;
}

#endif
