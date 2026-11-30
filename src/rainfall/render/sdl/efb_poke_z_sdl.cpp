#include "efb_poke_z_sdl.h"

#include "rainfall/log.h"
#include "rainfall/render/common/efb_poke_z.h"
#include "rainfall/render/gpu/gpu_pipeline.h"

#include <cstdlib>
#include <cstring>

namespace rainfall::efb {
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
    "cbuffer Params : register(b0, space3) { float4 rect; };\n"
    "Texture2D<float> depthTex : register(t0, space2);\n"
    "SamplerState depthSamp : register(s0, space2);\n"
    "struct PSOut { float4 color : SV_Target0; float depth : SV_Depth; };\n"
    "PSOut PSMain(float4 pos : SV_Position) {\n"
    "    PSOut o;\n"
    "    o.depth = depthTex.Load(int3(int2(pos.xy - rect.xy), 0));\n"
    "    o.color = 0;\n"
    "    return o;\n"
    "}\n";

SDL_GPUDevice* s_device = nullptr;
SDL_GPUTextureFormat s_colorFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
SDL_GPUTextureFormat s_depthFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
SDL_GPUShader* s_vertexShader = nullptr;
SDL_GPUShader* s_fragmentShader = nullptr;
SDL_GPUGraphicsPipeline* s_pipeline = nullptr;
SDL_GPUGraphicsPipeline* s_pipelineMrt = nullptr;
SDL_GPUSampler* s_sampler = nullptr;
SDL_GPUTexture* s_uploadTexture = nullptr;
SDL_GPUTransferBuffer* s_transferBuffer = nullptr;
u32* s_dirtyZ24 = nullptr;
u32 s_uploadWidth = 0;
u32 s_uploadHeight = 0;
u32 s_transferBytes = 0;
bool s_pending = false;
float s_renderRect[4] = {};

SDL_GPUGraphicsPipeline* createPipeline(u32 numColorTargets) {
    SDL_GPUColorTargetDescription colorTargets[2] = {};
    colorTargets[0].format = s_colorFormat;
    colorTargets[0].blend_state.enable_color_write_mask = true;
    colorTargets[0].blend_state.color_write_mask = 0;
    if (numColorTargets > 1) {
        colorTargets[1].format = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;
        colorTargets[1].blend_state.enable_color_write_mask = true;
        colorTargets[1].blend_state.color_write_mask = 0;
    }

    SDL_GPUGraphicsPipelineCreateInfo info = {};
    info.vertex_shader = s_vertexShader;
    info.fragment_shader = s_fragmentShader;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.enable_depth_write = true;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = s_depthFormat;
    info.target_info.num_color_targets = numColorTargets;
    info.target_info.color_target_descriptions = colorTargets;
    return SDL_CreateGPUGraphicsPipeline(s_device, &info);
}

bool ensureUploadResources(u32 width, u32 height) {
    const u32 bytes = width * height * (u32)sizeof(float);
    if (!s_uploadTexture || s_uploadWidth != width || s_uploadHeight != height) {
        if (s_uploadTexture) {
            SDL_ReleaseGPUTexture(s_device, s_uploadTexture);
            s_uploadTexture = nullptr;
        }
        SDL_GPUTextureCreateInfo info = {};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R32_FLOAT;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        s_uploadTexture = SDL_CreateGPUTexture(s_device, &info);
        if (!s_uploadTexture)
            return false;
        s_uploadWidth = width;
        s_uploadHeight = height;
    }
    if (!s_transferBuffer || s_transferBytes < bytes) {
        if (s_transferBuffer) {
            SDL_ReleaseGPUTransferBuffer(s_device, s_transferBuffer);
            s_transferBuffer = nullptr;
        }
        SDL_GPUTransferBufferCreateInfo info = {};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = bytes;
        s_transferBuffer = SDL_CreateGPUTransferBuffer(s_device, &info);
        if (!s_transferBuffer)
            return false;
        s_transferBytes = bytes;
    }
    return true;
}

}
} // namespace rainfall::efb
 // namespace

namespace rainfall::efb {
void pokeZSDLInit(SDL_GPUDevice* device, SDL_GPUTextureFormat colorFormat,
                       SDL_GPUTextureFormat depthFormat) {
    rainfall::efb::pokeZSDLShutdown();
    if (!device)
        return;

    s_device = device;
    s_colorFormat = colorFormat;
    s_depthFormat = depthFormat;
    s_vertexShader = rainfall::gpu::compileShaderFromHLSL(device, kVertexSource, "VSMain",
                                                SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
    s_fragmentShader = rainfall::gpu::compileShaderFromHLSL(device, kFragmentSource, "PSMain",
                                                  SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    if (!s_vertexShader || !s_fragmentShader) {
        rainfall::logging::error("sdl", "poke-Z shader compile failed");
        rainfall::efb::pokeZSDLShutdown();
        return;
    }

    s_pipeline = createPipeline(1);
    s_pipelineMrt = createPipeline(2);

    SDL_GPUSamplerCreateInfo samplerInfo = {};
    samplerInfo.min_filter = SDL_GPU_FILTER_NEAREST;
    samplerInfo.mag_filter = SDL_GPU_FILTER_NEAREST;
    samplerInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    samplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    s_sampler = SDL_CreateGPUSampler(device, &samplerInfo);

    if (!s_pipeline || !s_pipelineMrt || !s_sampler) {
        rainfall::logging::error("sdl", "poke-Z pipeline failed: %s", SDL_GetError());
        rainfall::efb::pokeZSDLShutdown();
        return;
    }

    namespace efb = rainfall::render::efb;
    s_dirtyZ24 = (u32*)malloc((size_t)efb::kPokeZWidth * efb::kPokeZHeight * sizeof(u32));
    if (!s_dirtyZ24) {
        rainfall::efb::pokeZSDLShutdown();
        return;
    }
    efb::pokeZInit();
}

void pokeZSDLShutdown() {
    if (s_device) {
        if (s_pipeline) SDL_ReleaseGPUGraphicsPipeline(s_device, s_pipeline);
        if (s_pipelineMrt) SDL_ReleaseGPUGraphicsPipeline(s_device, s_pipelineMrt);
        if (s_vertexShader) SDL_ReleaseGPUShader(s_device, s_vertexShader);
        if (s_fragmentShader) SDL_ReleaseGPUShader(s_device, s_fragmentShader);
        if (s_sampler) SDL_ReleaseGPUSampler(s_device, s_sampler);
        if (s_uploadTexture) SDL_ReleaseGPUTexture(s_device, s_uploadTexture);
        if (s_transferBuffer) SDL_ReleaseGPUTransferBuffer(s_device, s_transferBuffer);
    }
    free(s_dirtyZ24);
    s_device = nullptr;
    s_pipeline = nullptr;
    s_pipelineMrt = nullptr;
    s_vertexShader = nullptr;
    s_fragmentShader = nullptr;
    s_sampler = nullptr;
    s_uploadTexture = nullptr;
    s_transferBuffer = nullptr;
    s_dirtyZ24 = nullptr;
    s_uploadWidth = 0;
    s_uploadHeight = 0;
    s_transferBytes = 0;
    s_pending = false;
    rainfall::render::efb::pokeZShutdown();
}

bool pokeZSDLPrepare(SDL_GPUCommandBuffer* cmdBuf, bool willClearDepth,
                          int renderWidth, int renderHeight, int gameWidth, int gameHeight) {
    namespace efb = rainfall::render::efb;
    s_pending = false;
    if (!cmdBuf || !s_pipeline || !s_dirtyZ24)
        return false;

    efb::PokeZDirtyRect dirtyRect = {};
    if (!efb::pokeZTakeDirty(&dirtyRect, s_dirtyZ24,
                             (u32)efb::kPokeZWidth * efb::kPokeZHeight)) {
        if (willClearDepth)
            efb::pokeZOnDepthClear();
        return false;
    }

    if (gameWidth <= 0) gameWidth = 640;
    if (gameHeight <= 0) gameHeight = 480;
    const float scaleX = (float)renderWidth / (float)gameWidth;
    const float scaleY = (float)renderHeight / (float)gameHeight;
    s_renderRect[0] = (float)dirtyRect.x * scaleX;
    s_renderRect[1] = (float)dirtyRect.y * scaleY;
    s_renderRect[2] = (float)dirtyRect.w * scaleX;
    s_renderRect[3] = (float)dirtyRect.h * scaleY;
    if (s_renderRect[2] < 1.0f) s_renderRect[2] = 1.0f;
    if (s_renderRect[3] < 1.0f) s_renderRect[3] = 1.0f;

    const u32 width = dirtyRect.w;
    const u32 height = dirtyRect.h;
    if (!ensureUploadResources(width, height))
        return false;

    float* mapped = (float*)SDL_MapGPUTransferBuffer(s_device, s_transferBuffer, false);
    if (!mapped)
        return false;
    const u32 count = width * height;
    for (u32 i = 0; i < count; i++)
        mapped[i] = efb::gxZ24ToReversedDepth(s_dirtyZ24[i]);
    SDL_UnmapGPUTransferBuffer(s_device, s_transferBuffer);

    SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(cmdBuf);
    if (!copyPass)
        return false;
    SDL_GPUTextureTransferInfo source = {};
    source.transfer_buffer = s_transferBuffer;
    source.pixels_per_row = width;
    source.rows_per_layer = height;
    SDL_GPUTextureRegion destination = {};
    destination.texture = s_uploadTexture;
    destination.w = width;
    destination.h = height;
    destination.d = 1;
    SDL_UploadToGPUTexture(copyPass, &source, &destination, false);
    SDL_EndGPUCopyPass(copyPass);

    s_pending = true;
    return true;
}

void pokeZSDLApply(SDL_GPUCommandBuffer* cmdBuf, SDL_GPURenderPass* renderPass,
                        u32 numColorTargets, int renderWidth, int renderHeight) {
    if (!s_pending || !renderPass || !cmdBuf || !s_uploadTexture || !s_sampler)
        return;

    SDL_GPUGraphicsPipeline* pipeline = numColorTargets > 1 ? s_pipelineMrt : s_pipeline;
    if (!pipeline) {
        s_pending = false;
        return;
    }

    SDL_BindGPUGraphicsPipeline(renderPass, pipeline);
    SDL_PushGPUFragmentUniformData(cmdBuf, 0, s_renderRect, sizeof(s_renderRect));
    SDL_GPUTextureSamplerBinding binding = {};
    binding.texture = s_uploadTexture;
    binding.sampler = s_sampler;
    SDL_BindGPUFragmentSamplers(renderPass, 0, &binding, 1);

    SDL_GPUViewport viewport = {};
    viewport.w = (float)renderWidth;
    viewport.h = (float)renderHeight;
    viewport.max_depth = 1.0f;
    SDL_SetGPUViewport(renderPass, &viewport);

    SDL_Rect scissor = {};
    scissor.x = (int)s_renderRect[0];
    scissor.y = (int)s_renderRect[1];
    scissor.w = (int)(s_renderRect[2] + 0.5f);
    scissor.h = (int)(s_renderRect[3] + 0.5f);
    if (scissor.x < 0) { scissor.w += scissor.x; scissor.x = 0; }
    if (scissor.y < 0) { scissor.h += scissor.y; scissor.y = 0; }
    if (scissor.x + scissor.w > renderWidth) scissor.w = renderWidth - scissor.x;
    if (scissor.y + scissor.h > renderHeight) scissor.h = renderHeight - scissor.y;
    if (scissor.w > 0 && scissor.h > 0) {
        SDL_SetGPUScissor(renderPass, &scissor);
        SDL_DrawGPUPrimitives(renderPass, 3, 1, 0, 0);
    }

    SDL_Rect fullScissor = {0, 0, renderWidth, renderHeight};
    SDL_SetGPUScissor(renderPass, &fullScissor);
    s_pending = false;
}
} // namespace rainfall::efb

