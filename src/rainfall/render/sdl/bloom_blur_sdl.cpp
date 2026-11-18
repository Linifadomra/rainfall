#include "bloom_blur_sdl.h"

#include "rainfall/log.h"
#include "rainfall/render/gpu/gpu_pipeline.h"

namespace {

const char* kVertexSource =
    "struct VSOut { float4 pos : SV_Position; };\n"
    "VSOut VSMain(uint id : SV_VertexID) {\n"
    "    VSOut o;\n"
    "    float2 uv = float2((id << 1) & 2, id & 2);\n"
    "    o.pos = float4(uv * 2.0 - 1.0, 0.0, 1.0);\n"
    "    return o;\n"
    "}\n";

const char* kFragmentSource =
    "cbuffer Params : register(b0, space3) { float4 params; };\n"
    "Texture2D<float4> src : register(t0, space2);\n"
    "SamplerState srcSamp : register(s0, space2);\n"
    "float4 PSMain(float4 pos : SV_Position) : SV_Target0 {\n"
    "    uint w, h;\n"
    "    src.GetDimensions(w, h);\n"
    "    int2 c = int2(pos.xy);\n"
    "    int2 axis = params.y > 0.5 ? int2(1, 0) : int2(0, 1);\n"
    "    float4 sum = 0.0;\n"
    "    float count = 0.0;\n"
    "    [loop] for (int o = -(int)params.x; o <= (int)params.x; o++) {\n"
    "        int2 p = c + axis * o;\n"
    "        if (all(p >= 0) && p.x < (int)w && p.y < (int)h) {\n"
    "            sum += src.Load(int3(p, 0));\n"
    "            count += 1.0;\n"
    "        }\n"
    "    }\n"
    "    return sum / max(count, 1.0);\n"
    "}\n";

const char* kDepthAwareFragmentSource =
    "cbuffer Params : register(b0, space3) { float4 params; float4 depthMap; };\n"
    "Texture2D<float4> src : register(t0, space2);\n"
    "SamplerState srcSamp : register(s0, space2);\n"
    "Texture2D<float> depthTex : register(t1, space2);\n"
    "SamplerState depthSamp : register(s1, space2);\n"
    "float sceneDepth(int2 p, int2 depthSize) {\n"
    "    int2 d = int2(depthMap.xy + (float2(p) + 0.5) * depthMap.zw);\n"
    "    d = clamp(d, int2(0, 0), depthSize - 1);\n"
    "    return depthTex.Load(int3(d, 0));\n"
    "}\n"
    "float4 PSMain(float4 pos : SV_Position) : SV_Target0 {\n"
    "    uint w, h, dw, dh;\n"
    "    src.GetDimensions(w, h);\n"
    "    depthTex.GetDimensions(dw, dh);\n"
    "    int2 depthSize = int2(dw, dh);\n"
    "    int2 c = int2(pos.xy);\n"
    "    int2 axis = params.y > 0.5 ? int2(1, 0) : int2(0, 1);\n"
    "    float centerDepth = sceneDepth(c, depthSize);\n"
    "    float4 sum = 0.0;\n"
    "    float count = 0.0;\n"
    "    [loop] for (int o = -(int)params.x; o <= (int)params.x; o++) {\n"
    "        int2 p = c + axis * o;\n"
    "        if (all(p >= 0) && p.x < (int)w && p.y < (int)h) {\n"
    "            if (o == 0 || sceneDepth(p, depthSize) <= centerDepth * 1.05) {\n"
    "                sum += src.Load(int3(p, 0));\n"
    "                count += 1.0;\n"
    "            }\n"
    "        }\n"
    "    }\n"
    "    return sum / max(count, 1.0);\n"
    "}\n";

SDL_GPUDevice* s_device = nullptr;
SDL_GPUTextureFormat s_format = SDL_GPU_TEXTUREFORMAT_INVALID;
SDL_GPUShader* s_vs = nullptr;
SDL_GPUShader* s_fs = nullptr;
SDL_GPUGraphicsPipeline* s_pipeline = nullptr;
SDL_GPUShader* s_depthAwareFs = nullptr;
SDL_GPUGraphicsPipeline* s_depthAwarePipeline = nullptr;
SDL_GPUSampler* s_sampler = nullptr;
SDL_GPUTexture* s_temp = nullptr;
u16 s_tempWidth = 0;
u16 s_tempHeight = 0;
bool s_failed = false;

bool ensurePipeline(SDL_GPUDevice* device, SDL_GPUTextureFormat format) {
    if (s_pipeline != nullptr && s_device == device && s_format == format) {
        return true;
    }
    if (s_failed) {
        return false;
    }

    rfEfbBloomBlurSDL3Shutdown();
    s_device = device;
    s_format = format;

    s_vs = rfGPUCompileShaderFromHLSL(device, kVertexSource, "VSMain", SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
    s_fs = rfGPUCompileShaderFromHLSL(device, kFragmentSource, "PSMain", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);

    SDL_GPUColorTargetDescription target = {};
    target.format = format;

    SDL_GPUGraphicsPipelineCreateInfo info = {};
    info.vertex_shader = s_vs;
    info.fragment_shader = s_fs;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.target_info.num_color_targets = 1;
    info.target_info.color_target_descriptions = &target;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    s_pipeline = s_vs != nullptr && s_fs != nullptr ? SDL_CreateGPUGraphicsPipeline(device, &info) : nullptr;

    s_depthAwareFs = rfGPUCompileShaderFromHLSL(device, kDepthAwareFragmentSource, "PSMain", SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 1);
    if (s_vs != nullptr && s_depthAwareFs != nullptr) {
        info.fragment_shader = s_depthAwareFs;
        s_depthAwarePipeline = SDL_CreateGPUGraphicsPipeline(device, &info);
    }
    if (s_depthAwarePipeline == nullptr) {
        RF_ERROR("bloomblur", "depth-aware pipeline setup failed: %s", SDL_GetError());
    }

    SDL_GPUSamplerCreateInfo sampler = {};
    s_sampler = SDL_CreateGPUSampler(device, &sampler);

    if (s_pipeline == nullptr || s_sampler == nullptr) {
        RF_ERROR("bloomblur", "pipeline setup failed: %s", SDL_GetError());
        rfEfbBloomBlurSDL3Shutdown();
        s_failed = true;
        return false;
    }
    return true;
}

SDL_GPUTexture* ensureTemp(u16 width, u16 height) {
    if (s_temp == nullptr || s_tempWidth != width || s_tempHeight != height) {
        if (s_temp != nullptr) {
            SDL_ReleaseGPUTexture(s_device, s_temp);
        }

        SDL_GPUTextureCreateInfo info = {};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = s_format;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        s_temp = SDL_CreateGPUTexture(s_device, &info);
        s_tempWidth = width;
        s_tempHeight = height;
    }
    return s_temp;
}

void blurPass(SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTexture* src, SDL_GPUTexture* dst, int radius, bool horizontal) {
    SDL_GPUColorTargetInfo target = {};
    target.texture = dst;
    target.load_op = SDL_GPU_LOADOP_DONT_CARE;
    target.store_op = SDL_GPU_STOREOP_STORE;

    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmdBuf, &target, 1, nullptr);
    if (pass == nullptr) {
        return;
    }

    const SDL_GPUTextureSamplerBinding binding = {src, s_sampler};
    const float params[4] = {(float)radius, horizontal ? 1.0f : 0.0f, 0.0f, 0.0f};
    SDL_BindGPUGraphicsPipeline(pass, s_pipeline);
    SDL_BindGPUFragmentSamplers(pass, 0, &binding, 1);
    SDL_PushGPUFragmentUniformData(cmdBuf, 0, params, sizeof(params));
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
}

void depthAwareBlurPass(SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTexture* src, SDL_GPUTexture* dst, SDL_GPUTexture* depth,
                        int radius, bool horizontal, const float depthMap[4]) {
    SDL_GPUColorTargetInfo target = {};
    target.texture = dst;
    target.load_op = SDL_GPU_LOADOP_DONT_CARE;
    target.store_op = SDL_GPU_STOREOP_STORE;

    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmdBuf, &target, 1, nullptr);
    if (pass == nullptr) {
        return;
    }

    const SDL_GPUTextureSamplerBinding bindings[2] = {{src, s_sampler}, {depth, s_sampler}};
    const float params[8] = {(float)radius, horizontal ? 1.0f : 0.0f, 0.0f, 0.0f,
                             depthMap[0], depthMap[1], depthMap[2], depthMap[3]};
    SDL_BindGPUGraphicsPipeline(pass, s_depthAwarePipeline);
    SDL_BindGPUFragmentSamplers(pass, 0, bindings, 2);
    SDL_PushGPUFragmentUniformData(cmdBuf, 0, params, sizeof(params));
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
}

}

void rfEfbDepthAwareBlurSDL3(SDL_GPUDevice* device, SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTextureFormat format, SDL_GPUTexture* tex,
                             u16 width, u16 height, int radius, SDL_GPUTexture* depth, int depthX, int depthY, int depthW,
                             int depthH) {
    if (!ensurePipeline(device, format)) {
        return;
    }
    if (s_depthAwarePipeline == nullptr || depth == nullptr || width == 0 || height == 0) {
        rfEfbBloomBlurSDL3(device, cmdBuf, format, tex, width, height, radius);
        return;
    }

    const float depthMap[4] = {(float)depthX, (float)depthY, (float)depthW / (float)width, (float)depthH / (float)height};
    SDL_GPUTexture* temp = ensureTemp(width, height);
    if (temp != nullptr) {
        depthAwareBlurPass(cmdBuf, tex, temp, depth, radius, true, depthMap);
        depthAwareBlurPass(cmdBuf, temp, tex, depth, radius, false, depthMap);
    }
}

void rfEfbBloomBlurSDL3(SDL_GPUDevice* device, SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTextureFormat format, SDL_GPUTexture* tex, u16 width,
                        u16 height, int radius) {
    if (!ensurePipeline(device, format)) {
        return;
    }

    SDL_GPUTexture* temp = ensureTemp(width, height);
    if (temp != nullptr) {
        blurPass(cmdBuf, tex, temp, radius, true);
        blurPass(cmdBuf, temp, tex, radius, false);
    }
}

void rfEfbBloomBlurSDL3Shutdown(void) {
    if (s_device != nullptr) {
        if (s_temp != nullptr) SDL_ReleaseGPUTexture(s_device, s_temp);
        if (s_pipeline != nullptr) SDL_ReleaseGPUGraphicsPipeline(s_device, s_pipeline);
        if (s_depthAwarePipeline != nullptr) SDL_ReleaseGPUGraphicsPipeline(s_device, s_depthAwarePipeline);
        if (s_depthAwareFs != nullptr) SDL_ReleaseGPUShader(s_device, s_depthAwareFs);
        if (s_sampler != nullptr) SDL_ReleaseGPUSampler(s_device, s_sampler);
        if (s_vs != nullptr) SDL_ReleaseGPUShader(s_device, s_vs);
        if (s_fs != nullptr) SDL_ReleaseGPUShader(s_device, s_fs);
    }
    s_temp = nullptr;
    s_pipeline = nullptr;
    s_depthAwarePipeline = nullptr;
    s_depthAwareFs = nullptr;
    s_sampler = nullptr;
    s_vs = nullptr;
    s_fs = nullptr;
    s_device = nullptr;
    s_tempWidth = s_tempHeight = 0;
}
