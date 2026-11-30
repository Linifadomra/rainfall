#include "rainfall/dev/capture.h"
#include "rainfall/dev/core.h"
#include "rainfall/log.h"

#if RAINFALL_DEV_MODE

#include <cstdlib>

namespace rainfall::dev {
struct CapturedDraw {
    u32 index;
    u8 primitive;
    u32 vertexOffset;
    u32 vertCount;
    u64 shaderHash;
    rainfall::shader::Config shaderConfig;
    rainfall::gpu::RenderState renderState;
    rainfall::gpu::Viewport viewport;
    struct {
        bool valid;
        u16 width, height;
        u8 format;
        bool hasGpuTex;
    } textures[8];
    u8 numTexBindings;
    u8 numTevStages;
    u8 numTexGens;
    u8 cullMode;
};

static CapturedDraw* s_captures = nullptr;
static u32 s_captureCapacity = 0;
static u32 s_captureCount = 0;
static bool s_captureArmed = false;
static bool s_capturing = false;
} // namespace rainfall::dev


void rainfall::dev::captureInit(u32 maxDrawsPerCapture) {
    if (maxDrawsPerCapture == 0) maxDrawsPerCapture = 8192;
    s_captures = (CapturedDraw*)calloc(maxDrawsPerCapture, sizeof(CapturedDraw));
    s_captureCapacity = maxDrawsPerCapture;
    s_captureCount = 0;
    s_captureArmed = false;
    s_capturing = false;
}

void rainfall::dev::captureShutdown() {
    free(s_captures);
    s_captures = nullptr;
    s_captureCapacity = 0;
}

void rainfall::dev::captureBeginFrame() {
    if (s_captureArmed) {
        s_capturing = true;
        s_captureArmed = false;
        s_captureCount = 0;
    }
}

void rainfall::dev::captureEndFrame() {
    if (!s_capturing) return;
    s_capturing = false;

    RF_LOG(rainfall::dev::LogCategory::Capture, rainfall::LogLevel::Info, "Frame %u captured: %u draws", rainfall::dev::getFrameNumber(), s_captureCount);
}

void rainfall::dev::captureRecordDraw(const rainfall::gx::State* state,
                                      const rainfall::shader::Config* shaderConfig,
                                      u64 shaderHash,
                                      u8 primitive, u32 vertexOffset, u32 vertCount,
                                      const rainfall::gpu::RenderState* renderState,
                                      const rainfall::gpu::TexBinding* texBindings, u8 numTexBindings,
                                      const rainfall::gpu::Viewport* viewport) {
    if (!s_capturing || !s_captures) return;
    if (s_captureCount >= s_captureCapacity) return;

    CapturedDraw* d = &s_captures[s_captureCount];
    d->index = s_captureCount;
    d->primitive = primitive;
    d->vertexOffset = vertexOffset;
    d->vertCount = vertCount;
    d->shaderHash = shaderHash;
    d->shaderConfig = *shaderConfig;
    d->renderState = *renderState;
    if (viewport) d->viewport = *viewport;
    d->numTexBindings = numTexBindings;
    d->numTevStages = state->numTevStages;
    d->numTexGens = state->numTexGens;
    d->cullMode = (u8)state->cullMode;

    for (int i = 0; i < 8; i++) {
        d->textures[i].valid = state->textures[i].valid != 0;
        d->textures[i].width = state->textures[i].width;
        d->textures[i].height = state->textures[i].height;
        d->textures[i].format = (u8)state->textures[i].format;
        d->textures[i].hasGpuTex = state->textures[i].gpuTexture != nullptr;
    }

    s_captureCount++;
}

void rainfall::dev::captureTrigger() {
    s_captureArmed = true;
    RF_LOG(rainfall::dev::LogCategory::Capture, rainfall::LogLevel::Info, "Frame capture armed (will capture next frame)");
}

bool rainfall::dev::captureIsCapturing() { return s_capturing; }

#endif
