#include "rainfall/dev/capture.h"
#include "rainfall/dev/core.h"
#include "rainfall/log.h"

#if RAINFALL_DEV_MODE

#include <stdlib.h>
#include <filesystem>
namespace fs = std::filesystem;

#include "renderdoc_app.h"

#ifdef _WIN32
  #include <windows.h>
#else
  #include <dlfcn.h>
#endif

typedef struct CapturedDraw {
    u32 index;
    u8 primitive;
    u32 vertexOffset;
    u32 vertCount;
    u64 shaderHash;
    RFShaderConfig shaderConfig;
    RFGPURenderState renderState;
    RFGPUViewport viewport;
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
} CapturedDraw;

namespace {
CapturedDraw* captures = nullptr;
u32 captureCapacity = 0;
u32 captureCount = 0;
bool captureArmed = false;
bool capturing = false;
RENDERDOC_API_1_6_0* rdoc = nullptr;
bool replayLaunched = false;
fs::path captureDir = "captures";

void applyCaptureDir() {
    std::error_code ec;
    fs::create_directories(captureDir, ec);
    if (ec) {
        RF_LOG(RF_LOG_CAT_CAPTURE, RF_LOG_ERROR, "Can't create capture dir %s: %s",
               captureDir.string().c_str(), ec.message().c_str());
        return;
    }
    if (rdoc) {
        fs::path tmpl = captureDir / "rainfall";
        rdoc->SetCaptureFilePathTemplate(tmpl.string().c_str());
    }
}

void openReplayUI() {
    if (!rdoc) return;

    if (rdoc->IsTargetControlConnected()) {
        rdoc->ShowReplayUI();
        return;
    }
    if (replayLaunched) return;

    if (rdoc->LaunchReplayUI(1, nullptr) != 0) replayLaunched = true;
}


fs::path exeDir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return (n > 0 && n < MAX_PATH) ? fs::path(buf).parent_path() : fs::path();
#else
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::path() : p.parent_path();
#endif
}

void initRenderDoc() {
    pRENDERDOC_GetAPI getApi = nullptr;

#ifdef _WIN32
    _putenv_s("ENABLE_VULKAN_RENDERDOC_CAPTURE", "1");

    fs::path layerDir = exeDir() / "renderdoc";
    _putenv_s("VK_ADD_IMPLICIT_LAYER_PATH", layerDir.string().c_str());

    HMODULE mod = GetModuleHandleW(L"renderdoc.dll");
    if (!mod) {
        fs::path lib = exeDir() / "renderdoc" / "renderdoc.dll";
        mod = LoadLibraryExW(lib.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!mod) {
            RF_LOG(RF_LOG_CAT_CAPTURE, RF_LOG_ERROR, "RenderDoc missing: %s", lib.string().c_str());
            return;
        }
    }
    getApi = (pRENDERDOC_GetAPI)GetProcAddress(mod, "RENDERDOC_GetAPI");
#else
    setenv("ENABLE_VULKAN_RENDERDOC_CAPTURE", "1", 1);

    // Loader >= 1.3.234. Point at the dir containing the layer manifest.
    fs::path layerDir = exeDir() / "renderdoc" / "share" / "vulkan" / "implicit_layer.d";
    setenv("VK_ADD_IMPLICIT_LAYER_PATH", layerDir.c_str(), 1);

    void* mod = dlopen("librenderdoc.so", RTLD_NOW | RTLD_NOLOAD);
    if (!mod) {
        fs::path lib = exeDir() / "renderdoc" / "lib" / "librenderdoc.so";
        mod = dlopen(lib.c_str(), RTLD_NOW);
        if (!mod) {
            RF_LOG(RF_LOG_CAT_CAPTURE, RF_LOG_ERROR, "RenderDoc missing: %s", lib.c_str());
            return;
        }
    }
    getApi = (pRENDERDOC_GetAPI)dlsym(mod, "RENDERDOC_GetAPI");
#endif

    if (!getApi || !getApi(eRENDERDOC_API_Version_1_6_0, (void**)&rdoc)) {
        rdoc = nullptr;
        RF_LOG(RF_LOG_CAT_CAPTURE, RF_LOG_ERROR, "RenderDoc API 1.6.0 unavailable");
        return;
    }

    applyCaptureDir();
    rdoc->SetCaptureOptionU32(eRENDERDOC_Option_CaptureCallstacks, 1);
}
} // namespace

void rf_dev_capture_init(u32 maxDrawsPerCapture) {
    if (maxDrawsPerCapture == 0) maxDrawsPerCapture = 8192;
    captures = (CapturedDraw*)calloc(maxDrawsPerCapture, sizeof(CapturedDraw));
    captureCapacity = maxDrawsPerCapture;
    captureCount = 0;
    captureArmed = false;
    capturing = false;

    initRenderDoc();
}

void rf_dev_capture_shutdown(void) {
    free(captures);
    captures = nullptr;
    captureCapacity = 0;
}

void rf_dev_capture_begin_frame(void) {
    if (captureArmed) {
        capturing = true;
        captureArmed = false;
        captureCount = 0;
        if (rdoc) rdoc->StartFrameCapture(nullptr, nullptr);
    }
}

void rf_dev_capture_end_frame(void) {
    if (!capturing) return;
    capturing = false;

    bool ok = false;
    if (rdoc) ok = rdoc->EndFrameCapture(nullptr, nullptr) != 0;

    RF_LOG(RF_LOG_CAT_CAPTURE, RF_LOG_INFO, "Frame %u captured: %u draws (renderdoc: %s)",
           rfDevGetFrameNumber(), captureCount, ok ? "ok" : "off/failed");

    if (ok) openReplayUI();
}

void rf_dev_capture_record_draw(const RFGXState* state,
                             const RFShaderConfig* shaderConfig,
                             u64 shaderHash,
                             u8 primitive, u32 vertexOffset, u32 vertCount,
                             const RFGPURenderState* renderState,
                             const RFGPUTexBinding* texBindings, u8 numTexBindings,
                             const RFGPUViewport* viewport) {
    if (!capturing || !captures) return;
    if (captureCount >= captureCapacity) return;

    CapturedDraw* d = &captures[captureCount];
    d->index = captureCount;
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

    captureCount++;
}

void rf_dev_capture_trigger(void) {
    captureArmed = true;
    RF_LOG(RF_LOG_CAT_CAPTURE, RF_LOG_INFO, "Frame capture armed (will capture next frame)");
}

bool rf_dev_capture_is_capturing(void) { return capturing; }

void rf_dev_capture_set_dir(const char* dir) {
    captureDir = (dir && *dir) ? fs::path(dir) : fs::path("captures");
    applyCaptureDir();
}

#endif
