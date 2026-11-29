#if defined(__APPLE__)

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>

#include "rainfall/render/sdl/metalfx.h"
#include "rainfall/log.h"

#include <SDL3/SDL.h>
#include <cmath>
#include <cstdio>
#include <cstring>

#define RF_MFX_MAX_TEXTURE_SAMPLERS_PER_STAGE 16
#define RF_MFX_MAX_STORAGE_TEXTURES_PER_STAGE 8
#define RF_MFX_MAX_STORAGE_BUFFERS_PER_STAGE  8
#define RF_MFX_MAX_COMPUTE_WRITE_TEXTURES     8
#define RF_MFX_MAX_COMPUTE_WRITE_BUFFERS      8
#define RF_MFX_MAX_COLOR_TARGET_BINDINGS      8

typedef struct RFMFXPass {
    SDL_GPUCommandBuffer* command_buffer;
    bool in_progress;
} RFMFXPass;

typedef struct RFMFXComputePass {
    SDL_GPUCommandBuffer* command_buffer;
    bool in_progress;
    SDL_GPUComputePipeline* compute_pipeline;
    bool sampler_bound[RF_MFX_MAX_TEXTURE_SAMPLERS_PER_STAGE];
    bool read_only_storage_texture_bound[RF_MFX_MAX_STORAGE_TEXTURES_PER_STAGE];
    bool read_only_storage_buffer_bound[RF_MFX_MAX_STORAGE_BUFFERS_PER_STAGE];
    bool read_write_storage_texture_bound[RF_MFX_MAX_COMPUTE_WRITE_TEXTURES];
    bool read_write_storage_buffer_bound[RF_MFX_MAX_COMPUTE_WRITE_BUFFERS];
} RFMFXComputePass;

typedef struct RFMFXRenderPass {
    SDL_GPUCommandBuffer* command_buffer;
    bool in_progress;
    SDL_GPUTexture* color_targets[RF_MFX_MAX_COLOR_TARGET_BINDINGS];
    Uint32 num_color_targets;
    SDL_GPUTexture* depth_stencil_target;
    SDL_GPUGraphicsPipeline* graphics_pipeline;
    bool vertex_sampler_bound[RF_MFX_MAX_TEXTURE_SAMPLERS_PER_STAGE];
    bool vertex_storage_texture_bound[RF_MFX_MAX_STORAGE_TEXTURES_PER_STAGE];
    bool vertex_storage_buffer_bound[RF_MFX_MAX_STORAGE_BUFFERS_PER_STAGE];
    bool fragment_sampler_bound[RF_MFX_MAX_TEXTURE_SAMPLERS_PER_STAGE];
    bool fragment_storage_texture_bound[RF_MFX_MAX_STORAGE_TEXTURES_PER_STAGE];
    bool fragment_storage_buffer_bound[RF_MFX_MAX_STORAGE_BUFFERS_PER_STAGE];
} RFMFXRenderPass;

typedef struct RFMFXCommandBufferCommonHeader {
    SDL_GPUDevice* device;
    RFMFXRenderPass render_pass;
    RFMFXComputePass compute_pass;
    RFMFXPass copy_pass;
    bool swapchain_texture_acquired;
    bool submitted;
    bool ignore_render_pass_texture_validation;
} RFMFXCommandBufferCommonHeader;

typedef struct RFMFXMetalTexture {
    id handle;
    Sint32 referenceCount;
} RFMFXMetalTexture;

typedef struct RFMFXMetalTextureContainer {
    SDL_GPUTextureCreateInfo info;
    RFMFXMetalTexture* activeTexture;
} RFMFXMetalTextureContainer;

typedef struct RFMFXMetalCommandBuffer {
    RFMFXCommandBufferCommonHeader common;
    void* renderer;
    id handle;
} RFMFXMetalCommandBuffer;

typedef struct RFMFXMetalRendererPeek {
    SDL_GPUDevice* sdlGPUDevice;
    id device;
} RFMFXMetalRendererPeek;

typedef struct RFMFXMotionUniforms {
    float invCurrColMajor[16];
    float prevColMajor[16];
    float resolution[2];
    float pad[2];
} RFMFXMotionUniforms;

static float s_currProjView[16];
static float s_prevProjView[16];
static float s_invCurrProjView[16];
static float s_currEye[3];
static float s_prevEye[3];
static bool s_hasCurrMtx = false;
static bool s_hasPrevMtx = false;
static bool s_matricesDirty = false;

@interface RFMetalFXState : NSObject
@property (nonatomic, strong) id<MTLDevice> device;
@property (nonatomic, strong) id<MTLFXTemporalScaler> temporal;
@property (nonatomic, strong) id<MTLFXSpatialScaler> spatial;
@property (nonatomic, strong) id<MTLTexture> motionTexture;
@property (nonatomic, strong) id<MTLTexture> outputTexture;
@property (nonatomic, strong) id<MTLRenderPipelineState> blitPipeline;
@property (nonatomic, strong) id<MTLRenderPipelineState> motionPipeline;
@property (nonatomic, strong) id<MTLSamplerState> blitSampler;
@property (nonatomic, strong) id<MTLSamplerState> depthSampler;
@property (nonatomic, assign) NSUInteger inW;
@property (nonatomic, assign) NSUInteger inH;
@property (nonatomic, assign) NSUInteger outW;
@property (nonatomic, assign) NSUInteger outH;
@property (nonatomic, assign) MTLPixelFormat colorFormat;
@property (nonatomic, assign) MTLPixelFormat depthFormat;
@property (nonatomic, assign) MTLPixelFormat outputFormat;
@property (nonatomic, assign) BOOL preferTemporal;
@property (nonatomic, assign) BOOL temporalUnavailable;
@property (nonatomic, assign) BOOL needsReset;
@property (nonatomic, assign) BOOL announced;
@property (nonatomic, assign) BOOL announcedMotion;
@end

@implementation RFMetalFXState
@end

static RFMetalFXState* s_state = nil;
static SDL_GPUDevice* s_sdlDevice = nullptr;

static void RFMFXCopy16(float* dst, const float* src) {
    memcpy(dst, src, 16 * sizeof(float));
}

static void RFMFXTranspose16(float* dstColMajor, const float* srcRowMajor) {
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            dstColMajor[c * 4 + r] = srcRowMajor[r * 4 + c];
        }
    }
}

static bool RFMFXInvert4x4(float* out, const float* m) {
    float inv[16];
    inv[0] = m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
    inv[4] = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
    inv[8] = m[4]*m[9]*m[15] - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
    inv[12] = -m[4]*m[9]*m[14] + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
    inv[1] = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
    inv[5] = m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
    inv[9] = -m[0]*m[9]*m[15] + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
    inv[13] = m[0]*m[9]*m[14] - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
    inv[2] = m[1]*m[6]*m[15] - m[1]*m[7]*m[14] - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7] - m[13]*m[3]*m[6];
    inv[6] = -m[0]*m[6]*m[15] + m[0]*m[7]*m[14] + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7] + m[12]*m[3]*m[6];
    inv[10] = m[0]*m[5]*m[15] - m[0]*m[7]*m[13] - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7] - m[12]*m[3]*m[5];
    inv[14] = -m[0]*m[5]*m[14] + m[0]*m[6]*m[13] + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6] + m[12]*m[2]*m[5];
    inv[3] = -m[1]*m[6]*m[11] + m[1]*m[7]*m[10] + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7] + m[9]*m[3]*m[6];
    inv[7] = m[0]*m[6]*m[11] - m[0]*m[7]*m[10] - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7] - m[8]*m[3]*m[6];
    inv[11] = -m[0]*m[5]*m[11] + m[0]*m[7]*m[9] + m[4]*m[1]*m[11] - m[4]*m[3]*m[9] - m[8]*m[1]*m[7] + m[8]*m[3]*m[5];
    inv[15] = m[0]*m[5]*m[10] - m[0]*m[6]*m[9] - m[4]*m[1]*m[10] + m[4]*m[2]*m[9] + m[8]*m[1]*m[6] - m[8]*m[2]*m[5];

    float det = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
    if (fabsf(det) < 1e-12f) return false;
    float invDet = 1.0f / det;
    for (int i = 0; i < 16; i++) out[i] = inv[i] * invDet;
    return true;
}

static float RFMFXEyeDelta(void) {
    float dx = s_currEye[0] - s_prevEye[0];
    float dy = s_currEye[1] - s_prevEye[1];
    float dz = s_currEye[2] - s_prevEye[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

void RF_MetalFXSetProjViewMtx(const float projViewRowMajor[16]) {
    if (!projViewRowMajor) return;
    if (s_hasCurrMtx) {
        RFMFXCopy16(s_prevProjView, s_currProjView);
        s_hasPrevMtx = true;
    }
    RFMFXCopy16(s_currProjView, projViewRowMajor);
    s_hasCurrMtx = true;
    if (!RFMFXInvert4x4(s_invCurrProjView, s_currProjView)) {
        s_hasPrevMtx = false;
    }
    s_matricesDirty = true;
}

void RF_MetalFXSetCameraEye(float x, float y, float z) {
    if (s_hasCurrMtx) {
        s_prevEye[0] = s_currEye[0];
        s_prevEye[1] = s_currEye[1];
        s_prevEye[2] = s_currEye[2];
    }
    s_currEye[0] = x;
    s_currEye[1] = y;
    s_currEye[2] = z;
}

static id<MTLTexture> RFMFXGetMetalTexture(SDL_GPUTexture* texture) {
    if (!texture) return nil;
    RFMFXMetalTextureContainer* container = (RFMFXMetalTextureContainer*)texture;
    if (!container->activeTexture || !container->activeTexture->handle) return nil;
    return (id<MTLTexture>)container->activeTexture->handle;
}

static id<MTLCommandBuffer> RFMFXGetMetalCommandBuffer(SDL_GPUCommandBuffer* commandBuffer) {
    if (!commandBuffer) return nil;
    RFMFXMetalCommandBuffer* mcb = (RFMFXMetalCommandBuffer*)commandBuffer;
    id handle = mcb->handle;
    if (!handle || ![handle conformsToProtocol:@protocol(MTLCommandBuffer)]) return nil;
    return (id<MTLCommandBuffer>)handle;
}

static id<MTLDevice> RFMFXGetMetalDevice(SDL_GPUCommandBuffer* commandBuffer) {
    if (!commandBuffer) return nil;
    RFMFXMetalCommandBuffer* mcb = (RFMFXMetalCommandBuffer*)commandBuffer;
    if (!mcb->renderer) return nil;
    RFMFXMetalRendererPeek* renderer = (RFMFXMetalRendererPeek*)mcb->renderer;
    id device = renderer->device;
    if (!device || ![device conformsToProtocol:@protocol(MTLDevice)]) return nil;
    return (id<MTLDevice>)device;
}

static bool RFMFXDriverIsMetal(SDL_GPUDevice* device) {
    if (!device) return false;
    const char* driver = SDL_GetGPUDeviceDriver(device);
    return driver && strcmp(driver, "metal") == 0;
}

static id<MTLTexture> RFMFXCreateTexture(id<MTLDevice> device,
                                         NSUInteger width,
                                         NSUInteger height,
                                         MTLPixelFormat format,
                                         MTLTextureUsage usage) {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                    width:width
                                                                                   height:height
                                                                                mipmapped:NO];
    desc.usage = usage;
    desc.storageMode = MTLStorageModePrivate;
    return [device newTextureWithDescriptor:desc];
}

static void RFMFXClearTexture(id<MTLCommandBuffer> cmd,
                              id<MTLTexture> texture,
                              MTLClearColor clearColor) {
    if (!cmd || !texture) return;
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = texture;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.colorAttachments[0].clearColor = clearColor;
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rp];
    [enc endEncoding];
}

static bool RFMFXEnsureBlitPipeline(RFMetalFXState* state, MTLPixelFormat destFormat) {
    if (state.blitPipeline && state.outputFormat == destFormat) return true;

    NSError* error = nil;
    NSString* src = @
        "#include <metal_stdlib>\n"
        "using namespace metal;\n"
        "struct VSOut { float4 pos [[position]]; float2 uv; };\n"
        "vertex VSOut vs_main(uint vid [[vertex_id]]) {\n"
        "  float2 uv = float2((vid << 1) & 2u, vid & 2u);\n"
        "  VSOut o;\n"
        "  o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);\n"
        "  o.uv = uv;\n"
        "  return o;\n"
        "}\n"
        "fragment float4 fs_main(VSOut in [[stage_in]],\n"
        "    texture2d<float> tex [[texture(0)]],\n"
        "    sampler samp [[sampler(0)]]) {\n"
        "  return tex.sample(samp, in.uv);\n"
        "}\n";

    id<MTLLibrary> lib = [state.device newLibraryWithSource:src options:nil error:&error];
    if (!lib) {
        rainfall::logging::error("metalfx", "MetalFX blit library failed: %s",
                 error ? [[error localizedDescription] UTF8String] : "unknown");
        return false;
    }

    MTLRenderPipelineDescriptor* pdesc = [[MTLRenderPipelineDescriptor alloc] init];
    pdesc.vertexFunction = [lib newFunctionWithName:@"vs_main"];
    pdesc.fragmentFunction = [lib newFunctionWithName:@"fs_main"];
    pdesc.colorAttachments[0].pixelFormat = destFormat;
    state.blitPipeline = [state.device newRenderPipelineStateWithDescriptor:pdesc error:&error];
    if (!state.blitPipeline) {
        rainfall::logging::error("metalfx", "MetalFX blit PSO failed: %s",
                 error ? [[error localizedDescription] UTF8String] : "unknown");
        return false;
    }

    if (!state.blitSampler) {
        MTLSamplerDescriptor* sdesc = [[MTLSamplerDescriptor alloc] init];
        sdesc.minFilter = MTLSamplerMinMagFilterLinear;
        sdesc.magFilter = MTLSamplerMinMagFilterLinear;
        sdesc.sAddressMode = MTLSamplerAddressModeClampToEdge;
        sdesc.tAddressMode = MTLSamplerAddressModeClampToEdge;
        state.blitSampler = [state.device newSamplerStateWithDescriptor:sdesc];
    }
    state.outputFormat = destFormat;
    return true;
}

static bool RFMFXEnsureMotionPipeline(RFMetalFXState* state) {
    if (state.motionPipeline) return true;

    NSError* error = nil;
    NSString* src = @
        "#include <metal_stdlib>\n"
        "using namespace metal;\n"
        "struct Uniforms {\n"
        "  float4x4 invCurr;\n"
        "  float4x4 prev;\n"
        "  float2 resolution;\n"
        "  float2 pad;\n"
        "};\n"
        "struct VSOut { float4 pos [[position]]; float2 uv; };\n"
        "vertex VSOut vs_main(uint vid [[vertex_id]]) {\n"
        "  float2 uv = float2((vid << 1) & 2u, vid & 2u);\n"
        "  VSOut o;\n"
        "  o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);\n"
        "  o.uv = uv;\n"
        "  return o;\n"
        "}\n"
        "fragment float4 fs_main(VSOut in [[stage_in]],\n"
        "    depth2d<float> depthTex [[texture(0)]],\n"
        "    sampler depthSamp [[sampler(0)]],\n"
        "    constant Uniforms& u [[buffer(0)]]) {\n"
        "  float2 uv = in.uv;\n"
        "  float depth = 1.0 - depthTex.sample(depthSamp, uv);\n"
        "  if (depth >= 0.9999) return float4(0.0);\n"
        "  float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);\n"
        "  float4 clip = float4(ndc, depth, 1.0);\n"
        "  float4 world = u.invCurr * clip;\n"
        "  if (fabs(world.w) < 1e-8) return float4(0.0);\n"
        "  world /= world.w;\n"
        "  float4 prevClip = u.prev * world;\n"
        "  if (prevClip.w <= 1e-5) return float4(0.0);\n"
        "  float2 prevNdc = prevClip.xy / prevClip.w;\n"
        "  float2 prevUv = float2(prevNdc.x * 0.5 + 0.5, 0.5 - prevNdc.y * 0.5);\n"
        "  float2 motion = (prevUv - uv) * u.resolution;\n"
        "  return float4(motion, 0.0, 0.0);\n"
        "}\n";

    id<MTLLibrary> lib = [state.device newLibraryWithSource:src options:nil error:&error];
    if (!lib) {
        rainfall::logging::error("metalfx", "MetalFX motion library failed: %s",
                 error ? [[error localizedDescription] UTF8String] : "unknown");
        return false;
    }

    MTLRenderPipelineDescriptor* pdesc = [[MTLRenderPipelineDescriptor alloc] init];
    pdesc.vertexFunction = [lib newFunctionWithName:@"vs_main"];
    pdesc.fragmentFunction = [lib newFunctionWithName:@"fs_main"];
    pdesc.colorAttachments[0].pixelFormat = MTLPixelFormatRG16Float;
    state.motionPipeline = [state.device newRenderPipelineStateWithDescriptor:pdesc error:&error];
    if (!state.motionPipeline) {
        rainfall::logging::error("metalfx", "MetalFX motion PSO failed: %s",
                 error ? [[error localizedDescription] UTF8String] : "unknown");
        return false;
    }

    if (!state.depthSampler) {
        MTLSamplerDescriptor* sdesc = [[MTLSamplerDescriptor alloc] init];
        sdesc.minFilter = MTLSamplerMinMagFilterNearest;
        sdesc.magFilter = MTLSamplerMinMagFilterNearest;
        sdesc.sAddressMode = MTLSamplerAddressModeClampToEdge;
        sdesc.tAddressMode = MTLSamplerAddressModeClampToEdge;
        state.depthSampler = [state.device newSamplerStateWithDescriptor:sdesc];
    }
    return true;
}

static bool RFMFXBlitToDest(RFMetalFXState* state,
                            id<MTLCommandBuffer> cmd,
                            id<MTLTexture> src,
                            id<MTLTexture> dest,
                            Uint32 dstX, Uint32 dstY, Uint32 dstW, Uint32 dstH) {
    if (!RFMFXEnsureBlitPipeline(state, dest.pixelFormat)) return false;

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = dest;
    rp.colorAttachments[0].loadAction = MTLLoadActionLoad;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;

    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rp];
    if (!enc) return false;
    [enc setRenderPipelineState:state.blitPipeline];
    [enc setFragmentTexture:src atIndex:0];
    [enc setFragmentSamplerState:state.blitSampler atIndex:0];
    [enc setViewport:(MTLViewport){ (double)dstX, (double)dstY, (double)dstW, (double)dstH, 0.0, 1.0 }];
    [enc setScissorRect:(MTLScissorRect){ dstX, dstY, dstW, dstH }];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
    return true;
}

static bool RFMFXEncodeMotionVectors(RFMetalFXState* state,
                                     id<MTLCommandBuffer> cmd,
                                     id<MTLTexture> depthTex,
                                     NSUInteger width,
                                     NSUInteger height) {
    if (!s_hasCurrMtx || !s_hasPrevMtx) {
        RFMFXClearTexture(cmd, state.motionTexture, MTLClearColorMake(0, 0, 0, 0));
        return false;
    }
    if (!RFMFXEnsureMotionPipeline(state)) {
        RFMFXClearTexture(cmd, state.motionTexture, MTLClearColorMake(0, 0, 0, 0));
        return false;
    }

    if (RFMFXEyeDelta() > 50.0f) {
        RFMFXClearTexture(cmd, state.motionTexture, MTLClearColorMake(0, 0, 0, 0));
        state.needsReset = YES;
        return false;
    }

    RFMFXMotionUniforms uniforms = {};
    RFMFXTranspose16(uniforms.invCurrColMajor, s_invCurrProjView);
    RFMFXTranspose16(uniforms.prevColMajor, s_prevProjView);
    uniforms.resolution[0] = (float)width;
    uniforms.resolution[1] = (float)height;

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = state.motionTexture;
    rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;

    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rp];
    if (!enc) return false;
    [enc setRenderPipelineState:state.motionPipeline];
    [enc setFragmentTexture:depthTex atIndex:0];
    [enc setFragmentSamplerState:state.depthSampler atIndex:0];
    [enc setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
    return true;
}

static bool RFMFXEnsureMotionTexture(RFMetalFXState* state,
                                     id<MTLCommandBuffer> cmd,
                                     NSUInteger width,
                                     NSUInteger height,
                                     MTLTextureUsage usage) {
    if (state.motionTexture &&
        state.motionTexture.width == width &&
        state.motionTexture.height == height) {
        return true;
    }

    state.motionTexture = RFMFXCreateTexture(state.device, width, height,
                                             MTLPixelFormatRG16Float,
                                             usage | MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
    if (!state.motionTexture) return false;
    RFMFXClearTexture(cmd, state.motionTexture, MTLClearColorMake(0, 0, 0, 0));
    state.needsReset = YES;
    return true;
}

static bool RFMFXEnsureOutputTexture(RFMetalFXState* state,
                                     NSUInteger width,
                                     NSUInteger height,
                                     MTLPixelFormat format,
                                     MTLTextureUsage usage) {
    if (state.outputTexture &&
        state.outputTexture.width == width &&
        state.outputTexture.height == height &&
        state.outputTexture.pixelFormat == format) {
        return true;
    }
    state.outputTexture = RFMFXCreateTexture(state.device, width, height, format,
                                             usage | MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget);
    return state.outputTexture != nil;
}

static bool RFMFXRebuildTemporal(RFMetalFXState* state,
                                 MTLPixelFormat colorFmt,
                                 MTLPixelFormat depthFmt,
                                 NSUInteger inW, NSUInteger inH,
                                 NSUInteger outW, NSUInteger outH) {
    if (![MTLFXTemporalScalerDescriptor supportsDevice:state.device]) return false;

    float minScale = 1.0f;
    float maxScale = 3.0f;
    if (@available(macOS 14.0, iOS 17.0, *)) {
        minScale = [MTLFXTemporalScalerDescriptor supportedInputContentMinScaleForDevice:state.device];
        maxScale = [MTLFXTemporalScalerDescriptor supportedInputContentMaxScaleForDevice:state.device];
    }

    float scale = (float)outW / (float)inW;
    float scaleY = (float)outH / (float)inH;
    if (scaleY > scale) scale = scaleY;
    if (scale < minScale || scale > maxScale) return false;

    MTLFXTemporalScalerDescriptor* desc = [[MTLFXTemporalScalerDescriptor alloc] init];
    desc.colorTextureFormat = colorFmt;
    desc.depthTextureFormat = depthFmt;
    desc.motionTextureFormat = MTLPixelFormatRG16Float;
    desc.outputTextureFormat = colorFmt;
    desc.inputWidth = inW;
    desc.inputHeight = inH;
    desc.outputWidth = outW;
    desc.outputHeight = outH;
    desc.inputContentPropertiesEnabled = YES;
    desc.inputContentMinScale = minScale;
    desc.inputContentMaxScale = maxScale;
    desc.autoExposureEnabled = YES;
    desc.requiresSynchronousInitialization = NO;

    state.temporal = [desc newTemporalScalerWithDevice:state.device];
    if (!state.temporal) return false;

    state.temporal.motionVectorScaleX = 1.0f;
    state.temporal.motionVectorScaleY = 1.0f;
    state.temporal.depthReversed = YES;
    state.temporal.jitterOffsetX = 0.0f;
    state.temporal.jitterOffsetY = 0.0f;

    state.inW = inW;
    state.inH = inH;
    state.outW = outW;
    state.outH = outH;
    state.colorFormat = colorFmt;
    state.depthFormat = depthFmt;
    state.needsReset = YES;
    return true;
}

static bool RFMFXRebuildSpatial(RFMetalFXState* state,
                                MTLPixelFormat colorFmt,
                                NSUInteger inW, NSUInteger inH,
                                NSUInteger outW, NSUInteger outH) {
    if (![MTLFXSpatialScalerDescriptor supportsDevice:state.device]) return false;

    MTLFXSpatialScalerDescriptor* desc = [[MTLFXSpatialScalerDescriptor alloc] init];
    desc.colorTextureFormat = colorFmt;
    desc.outputTextureFormat = colorFmt;
    desc.inputWidth = inW;
    desc.inputHeight = inH;
    desc.outputWidth = outW;
    desc.outputHeight = outH;
    desc.colorProcessingMode = MTLFXSpatialScalerColorProcessingModePerceptual;

    state.spatial = [desc newSpatialScalerWithDevice:state.device];
    if (!state.spatial) return false;

    state.inW = inW;
    state.inH = inH;
    state.outW = outW;
    state.outH = outH;
    state.colorFormat = colorFmt;
    return true;
}

static RFMetalFXState* RFMFXGetState(id<MTLDevice> device) {
    if (s_state && s_state.device == device) return s_state;
    s_state = [[RFMetalFXState alloc] init];
    s_state.device = device;
    s_state.preferTemporal = YES;
    s_state.needsReset = YES;

    const char* mode = SDL_getenv("RF_METALFX");
    if (mode && (strcmp(mode, "spatial") == 0 || strcmp(mode, "2") == 0)) {
        s_state.preferTemporal = NO;
    }
    return s_state;
}

bool RF_MetalFXIsSupported(SDL_GPUDevice* device) {
    if (!RFMFXDriverIsMetal(device)) return false;
    if (@available(macOS 13.0, iOS 16.0, *)) return true;
    return false;
}

void RF_MetalFXShutdown(void) {
    s_state = nil;
    s_sdlDevice = nullptr;
    s_hasCurrMtx = false;
    s_hasPrevMtx = false;
    s_matricesDirty = false;
}

bool RF_MetalFXUpscale(
    SDL_GPUDevice* device,
    SDL_GPUCommandBuffer* commandBuffer,
    SDL_GPUTexture* color, Uint32 colorW, Uint32 colorH,
    SDL_GPUTexture* depth,
    SDL_GPUTexture* motion,
    SDL_GPUTexture* dest, Uint32 dstX, Uint32 dstY, Uint32 dstW, Uint32 dstH)
{
    if (@available(macOS 13.0, iOS 16.0, *)) {
        if (!device || !commandBuffer || !color || !dest) return false;
        if (!RFMFXDriverIsMetal(device)) return false;
        if (colorW == 0 || colorH == 0 || dstW == 0 || dstH == 0) return false;
        if (colorW >= dstW && colorH >= dstH) return false;

        id<MTLCommandBuffer> mtlCmd = RFMFXGetMetalCommandBuffer(commandBuffer);
        id<MTLDevice> mtlDevice = RFMFXGetMetalDevice(commandBuffer);
        id<MTLTexture> colorTex = RFMFXGetMetalTexture(color);
        id<MTLTexture> destTex = RFMFXGetMetalTexture(dest);
        id<MTLTexture> depthTex = depth ? RFMFXGetMetalTexture(depth) : nil;
        id<MTLTexture> motionTex = motion ? RFMFXGetMetalTexture(motion) : nil;

        if (!mtlCmd || !mtlDevice || !colorTex || !destTex) return false;

        bool depthOk = depthTex != nil &&
            (depthTex.pixelFormat == MTLPixelFormatDepth32Float ||
             depthTex.pixelFormat == MTLPixelFormatDepth32Float_Stencil8 ||
             depthTex.pixelFormat == MTLPixelFormatDepth16Unorm);

        RFMetalFXState* state = RFMFXGetState(mtlDevice);
        s_sdlDevice = device;

        const bool wantTemporal = state.preferTemporal && depthOk;
        bool sizeChanged = (state.inW != colorW || state.inH != colorH ||
                            state.outW != dstW || state.outH != dstH ||
                            state.colorFormat != colorTex.pixelFormat);

        if (sizeChanged)
            state.temporalUnavailable = NO;

        if (wantTemporal && !state.temporalUnavailable) {
            if (!state.temporal || sizeChanged || state.depthFormat != depthTex.pixelFormat) {
                state.temporal = nil;
                if (!RFMFXRebuildTemporal(state, colorTex.pixelFormat, depthTex.pixelFormat,
                                          colorW, colorH, dstW, dstH)) {
                    state.temporalUnavailable = YES;
                }
            }
        }

        if ((!wantTemporal || !state.temporal) && (!state.spatial || sizeChanged)) {
            state.spatial = nil;
            if (!RFMFXRebuildSpatial(state, colorTex.pixelFormat, colorW, colorH, dstW, dstH)) {
                return false;
            }
        }

        if (state.temporal && wantTemporal) {
            const bool useExternalMotion = (motionTex != nil &&
                motionTex.width == colorW && motionTex.height == colorH &&
                (motionTex.pixelFormat == MTLPixelFormatRG16Float ||
                 motionTex.pixelFormat == MTLPixelFormatRGBA16Float));

            id<MTLTexture> mvTex = nil;
            bool wroteMotion = false;
            if (useExternalMotion) {
                mvTex = motionTex;
                wroteMotion = true;
            } else {
                if (!RFMFXEnsureMotionTexture(state, mtlCmd, colorW, colorH,
                                              state.temporal.motionTextureUsage)) {
                    return false;
                }
                wroteMotion = RFMFXEncodeMotionVectors(state, mtlCmd, depthTex, colorW, colorH);
                mvTex = state.motionTexture;
            }

            const bool directOutput = (dstX == 0 && dstY == 0 &&
                ((destTex.usage & state.temporal.outputTextureUsage) == state.temporal.outputTextureUsage));

            id<MTLTexture> targetOutput = state.outputTexture;
            if (directOutput) {
                targetOutput = destTex;
            } else {
                if (!RFMFXEnsureOutputTexture(state, dstW, dstH, colorTex.pixelFormat,
                                              state.temporal.outputTextureUsage)) {
                    return false;
                }
                targetOutput = state.outputTexture;
            }

            if (!wroteMotion) state.needsReset = YES;

            state.temporal.reset = state.needsReset;
            state.needsReset = NO;
            state.temporal.colorTexture = colorTex;
            state.temporal.depthTexture = depthTex;
            state.temporal.motionTexture = mvTex;
            state.temporal.outputTexture = targetOutput;
            state.temporal.inputContentWidth = colorW;
            state.temporal.inputContentHeight = colorH;
            state.temporal.jitterOffsetX = 0.0f;
            state.temporal.jitterOffsetY = 0.0f;

            [state.temporal encodeToCommandBuffer:mtlCmd];

            if (!directOutput) {
                if (!RFMFXBlitToDest(state, mtlCmd, state.outputTexture, destTex,
                                     dstX, dstY, dstW, dstH)) {
                    return false;
                }
            }

            if (!state.announced) {
                state.announced = YES;
                rainfall::logging::info("metalfx", "MetalFX temporal active %ux%u -> %ux%u",
                        colorW, colorH, dstW, dstH);
            }
            if (wroteMotion && !state.announcedMotion) {
                state.announcedMotion = YES;
                rainfall::logging::info("metalfx", "MetalFX %s motion vectors enabled",
                        useExternalMotion ? "per-draw" : "camera");
            }
            return true;
        }

        if (state.spatial) {
            const bool directOutput = (dstX == 0 && dstY == 0 &&
                ((destTex.usage & state.spatial.outputTextureUsage) == state.spatial.outputTextureUsage));

            id<MTLTexture> targetOutput = state.outputTexture;
            if (directOutput) {
                targetOutput = destTex;
            } else {
                if (!RFMFXEnsureOutputTexture(state, dstW, dstH, colorTex.pixelFormat,
                                              state.spatial.outputTextureUsage)) {
                    return false;
                }
                targetOutput = state.outputTexture;
            }

            state.spatial.colorTexture = colorTex;
            state.spatial.outputTexture = targetOutput;
            state.spatial.inputContentWidth = colorW;
            state.spatial.inputContentHeight = colorH;
            [state.spatial encodeToCommandBuffer:mtlCmd];

            if (!directOutput) {
                if (!RFMFXBlitToDest(state, mtlCmd, state.outputTexture, destTex,
                                     dstX, dstY, dstW, dstH)) {
                    return false;
                }
            }

            if (!state.announced) {
                state.announced = YES;
                rainfall::logging::info("metalfx", "MetalFX spatial active %ux%u -> %ux%u",
                        colorW, colorH, dstW, dstH);
            }
            return true;
        }

        return false;
    }
    return false;
}

bool SDL_RF_MetalFXSpatial(
    SDL_GPUCommandBuffer* commandBuffer,
    SDL_GPUTexture* source, Uint32 srcW, Uint32 srcH,
    SDL_GPUTexture* dest, Uint32 dstX, Uint32 dstY, Uint32 dstW, Uint32 dstH)
{
    SDL_GPUDevice* device = s_sdlDevice;
    if (!device && commandBuffer) {
        RFMFXMetalCommandBuffer* mcb = (RFMFXMetalCommandBuffer*)commandBuffer;
        device = mcb->common.device;
    }
    return RF_MetalFXUpscale(device, commandBuffer, source, srcW, srcH,
                             nullptr, nullptr, dest, dstX, dstY, dstW, dstH);
}

#endif
