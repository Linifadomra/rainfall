#include "rainfall/utility/enum_utils.h"
#include "rainfall/dev/overlay.h"
#include "rainfall/dev/core.h"
#include "rainfall/dev/stats.h"
#include "rainfall/dev/tweaker.h"
#include "rainfall/dev/snapshot.h"
#include "rainfall/dev/console.h"
#include "rainfall/render/gx_internal/state.h"
#include "rainfall/render/gpu/gpu_pipeline.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/texture/texture_pack.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/log.h"
#include <atomic>
#include <mutex>
#include "rainfall/input/hooks.h"
#include "rainfall/input/gamepad.h"
#include "rainfall/input/input.hpp"
#include "dolphin/pad.h"

#if RAINFALL_DEV_MODE

#include <SDL3/SDL.h>
#include <cstdio>

#include "rainfall/render/gx_internal/device.hpp"

#ifdef RAINFALL_HAS_IMGUI
#include "imgui.h"
#include "imgui_internal.h"
#include "rainfall/dev/fonts/roboto_medium_font.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlgpu3.h"
#if HAS_OPENGL_BACKEND
#include "imgui_impl_opengl3.h"
#include "../render/gl/backend_gl_internal.h"
#endif
#endif

namespace rainfall::dev {
enum class OverlayBackend { None, SDLGPU, GL };
} // namespace rainfall::dev

namespace rainfall::dev {
static bool s_visible = false;
static std::atomic<bool> s_initialized{false};
static rainfall::dev::OverlayBackend s_backend = rainfall::dev::OverlayBackend::None;
static SDL_GPUDevice* s_device = nullptr;
static SDL_Window* s_window = nullptr;
static SDL_GPUTextureFormat s_swapchainFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

static bool s_showStats = false;
static bool s_showTweaker = false;
static bool s_showLog = false;
static bool s_showGXState = false;
static bool s_showShaders = false;
static bool s_showTexturePacks = false;
static bool s_showTextureMemory = false;
static bool s_showInputViewer = false;
static bool s_pinInputViewer = false;
static bool s_showFPSCounter    = false;
static bool s_fpsCounterDetailed = true;

#define FPS_HISTORY_LEN 128
static float s_loopMsHistory[FPS_HISTORY_LEN]   = {};
static float s_fpsHistory[FPS_HISTORY_LEN]       = {};
static float s_renderMsHistory[FPS_HISTORY_LEN]  = {};
static int   s_perfHistIdx     = 0;
static int   s_perfHistCount   = 0;
static std::atomic<float> s_lastRenderMs{0.0f};
static std::atomic<float> s_lastRenderWaitMs{0.0f};
static std::atomic<u32>   s_lastDraws{0};
static std::atomic<u32>   s_lastPreMerge{0};

static std::mutex s_hostCallbacksMutex;
static void (*s_hostOverlayCallback)() = nullptr;
static void (*s_hostFrameCallback)() = nullptr;
static void (*s_hostMenuCallback)() = nullptr;
#ifdef RAINFALL_HAS_IMGUI
static std::mutex s_iniPathMutex;
static char s_pendingIniPath[1024] = {};
static char s_activeIniPath[1024] = {};
static bool s_hasCustomIniPath = false;
static bool s_iniPathDirty = false;
#endif
static bool s_frameVisible = false;
static bool s_frameStarted = false;

static float s_deltaTime = 0.0f;
static float s_smoothedFps = 0.0f;

static float getFPS() {
    return s_smoothedFps;
}

#ifdef RAINFALL_HAS_IMGUI
} // namespace rainfall::dev

namespace rainfall::dev {
static void overlayUploadPendingTextures(ImDrawData* drawData) {
    if (!drawData || drawData->Textures == nullptr) return;

    bool needsUpload = false;
    for (ImTextureData* tex : *drawData->Textures) {
        if (tex->Status != ImTextureStatus_OK) {
            needsUpload = true;
            break;
        }
    }
    if (!needsUpload) return;

    if (s_backend == rainfall::dev::OverlayBackend::GL) {
#if HAS_OPENGL_BACKEND
        if (!rainfall::gl::acquireContext()) return;
        ImGui_ImplOpenGL3_NewFrame();
        for (ImTextureData* tex : *drawData->Textures) {
            if (tex->Status != ImTextureStatus_OK)
                ImGui_ImplOpenGL3_UpdateTexture(tex);
        }
        rainfall::gl::releaseContext();
#endif
        return;
    }

    rainfall::gpu::DeviceScopeLock lock;
    for (ImTextureData* tex : *drawData->Textures) {
        if (tex->Status != ImTextureStatus_OK)
            ImGui_ImplSDLGPU3_UpdateTexture(tex);
    }
}
} // namespace rainfall::dev


namespace rainfall::dev {
struct Panel;
} // namespace rainfall::dev

namespace rainfall::dev {
static void applyTheme();

static void drawMenuBar();
static void drawStatsPanel(const rainfall::dev::Panel&);
static void drawTweakerPanel(const rainfall::dev::Panel&);
static void drawLogPanel(const rainfall::dev::Panel&);
static void drawGXStatePanel(const rainfall::dev::Panel&);
static void drawShaderPanel(const rainfall::dev::Panel&);
static void drawTexturePackPanel(const rainfall::dev::Panel&);
static void drawTextureMemoryPanel(const rainfall::dev::Panel&);
static void drawInputViewerPanel(const rainfall::dev::Panel&);
static void drawPinnedInputViewer();
static void drawFPSCounter();
} // namespace rainfall::dev


namespace rainfall::dev {
struct Panel {
    const char* menuLabel;
    const char* windowTitle;
    bool*       visible;
    ImVec2      defaultPos;
    ImVec2      defaultSize;
    void        (*draw)(const rainfall::dev::Panel&);
};
} // namespace rainfall::dev

namespace rainfall::dev {
static bool beginPanel(const rainfall::dev::Panel& panel) {
    ImGui::SetNextWindowPos(panel.defaultPos, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(panel.defaultSize, ImGuiCond_FirstUseEver);
    return ImGui::Begin(panel.windowTitle, panel.visible);
}

static rainfall::dev::Panel s_panels[] = {
    { "Stats",      "Stats",              &s_showStats,   ImVec2(10, 30),   ImVec2(340, 480), drawStatsPanel },
    { "GX Tweaker", "GX Tweaker",         &s_showTweaker, ImVec2(340, 30),  ImVec2(320, 500), drawTweakerPanel },
    { "Dev Log",    "Dev Log",            &s_showLog,     ImVec2(10, 450),  ImVec2(650, 250), drawLogPanel },
    { "GX State",   "GX State Inspector", &s_showGXState, ImVec2(670, 30),  ImVec2(400, 600), drawGXStatePanel },
    { "Shaders",    "Shader Cache",       &s_showShaders, ImVec2(670, 300), ImVec2(500, 400), drawShaderPanel },
    { "Texture Packs", "Texture Packs",   &s_showTexturePacks, ImVec2(340, 380), ImVec2(360, 290), drawTexturePackPanel },
    { "Texture Memory", "Texture Memory", &s_showTextureMemory, ImVec2(1080, 30), ImVec2(520, 560), drawTextureMemoryPanel },
    { "Input Viewer", "Input Viewer",     &s_showInputViewer, ImVec2(10, 520),  ImVec2(380, 360), drawInputViewerPanel },
};

static void applyTheme() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();

    style.WindowRounding    = 6.0f;
    style.ChildRounding     = 6.0f;
    style.PopupRounding     = 6.0f;
    style.FrameRounding     = 4.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding      = 4.0f;
    style.TabRounding       = 4.0f;

    style.WindowBorderSize  = 0.0f;
    style.ChildBorderSize   = 0.0f;
    style.PopupBorderSize   = 1.0f;
    style.FrameBorderSize   = 0.0f;

    style.WindowPadding     = ImVec2(10, 10);
    style.FramePadding      = ImVec2(8, 4);
    style.ItemSpacing       = ImVec2(8, 6);
    style.ItemInnerSpacing  = ImVec2(6, 6);
    style.ScrollbarSize     = 14.0f;
    style.GrabMinSize       = 10.0f;
    style.IndentSpacing     = 18.0f;

    style.WindowTitleAlign  = ImVec2(0.0f, 0.5f);
    style.Alpha             = 1.0f;

    ImVec4* c = style.Colors;
    const ImVec4 bg        (0.098f, 0.106f, 0.129f, 1.00f);
    const ImVec4 bgElevated(0.129f, 0.141f, 0.169f, 1.00f);
    const ImVec4 bgSunken  (0.075f, 0.082f, 0.102f, 1.00f);
    const ImVec4 border    (0.220f, 0.235f, 0.271f, 0.60f);
    const ImVec4 textMain  (0.882f, 0.894f, 0.910f, 1.00f);
    const ImVec4 textDim   (0.557f, 0.576f, 0.616f, 1.00f);
    const ImVec4 accent    (0.317f, 0.541f, 0.976f, 1.00f);
    const ImVec4 accentDim (0.317f, 0.541f, 0.976f, 0.60f);
    const ImVec4 accentHi  (0.420f, 0.620f, 1.000f, 1.00f);

    c[ImGuiCol_Text]                  = textMain;
    c[ImGuiCol_TextDisabled]          = textDim;
    c[ImGuiCol_WindowBg]              = bg;
    c[ImGuiCol_ChildBg]               = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg]               = bgElevated;
    c[ImGuiCol_Border]                = border;
    c[ImGuiCol_BorderShadow]          = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg]               = bgSunken;
    c[ImGuiCol_FrameBgHovered]        = ImVec4(0.110f, 0.122f, 0.153f, 1.00f);
    c[ImGuiCol_FrameBgActive]         = ImVec4(0.125f, 0.141f, 0.180f, 1.00f);
    c[ImGuiCol_TitleBg]               = bgSunken;
    c[ImGuiCol_TitleBgActive]         = bgElevated;
    c[ImGuiCol_TitleBgCollapsed]      = bgSunken;
    c[ImGuiCol_MenuBarBg]             = bgElevated;
    c[ImGuiCol_ScrollbarBg]           = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]         = ImVec4(0.235f, 0.251f, 0.290f, 1.00f);
    c[ImGuiCol_ScrollbarGrabHovered]  = ImVec4(0.290f, 0.310f, 0.357f, 1.00f);
    c[ImGuiCol_ScrollbarGrabActive]   = accentDim;
    c[ImGuiCol_CheckMark]             = accentHi;
    c[ImGuiCol_SliderGrab]            = accent;
    c[ImGuiCol_SliderGrabActive]      = accentHi;
    c[ImGuiCol_Button]                = ImVec4(0.176f, 0.192f, 0.235f, 1.00f);
    c[ImGuiCol_ButtonHovered]         = ImVec4(0.220f, 0.239f, 0.290f, 1.00f);
    c[ImGuiCol_ButtonActive]          = accentDim;
    c[ImGuiCol_Header]                = ImVec4(0.176f, 0.192f, 0.235f, 1.00f);
    c[ImGuiCol_HeaderHovered]         = ImVec4(0.220f, 0.239f, 0.290f, 1.00f);
    c[ImGuiCol_HeaderActive]          = accentDim;
    c[ImGuiCol_Separator]             = border;
    c[ImGuiCol_SeparatorHovered]      = accentDim;
    c[ImGuiCol_SeparatorActive]       = accent;
    c[ImGuiCol_ResizeGrip]            = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ResizeGripHovered]     = accentDim;
    c[ImGuiCol_ResizeGripActive]      = accent;
    c[ImGuiCol_Tab]                   = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TabHovered]            = ImVec4(0.220f, 0.239f, 0.290f, 1.00f);
    c[ImGuiCol_TabSelected]           = bgElevated;
    c[ImGuiCol_TabSelectedOverline]   = accent;
    c[ImGuiCol_TabDimmed]             = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TabDimmedSelected]     = bgElevated;
    c[ImGuiCol_TabDimmedSelectedOverline] = accentDim;
    c[ImGuiCol_PlotLines]             = accent;
    c[ImGuiCol_PlotLinesHovered]      = accentHi;
    c[ImGuiCol_PlotHistogram]         = accent;
    c[ImGuiCol_PlotHistogramHovered]  = accentHi;
    c[ImGuiCol_TableHeaderBg]         = bgElevated;
    c[ImGuiCol_TableBorderStrong]     = border;
    c[ImGuiCol_TableBorderLight]      = ImVec4(border.x, border.y, border.z, 0.30f);
    c[ImGuiCol_TableRowBg]            = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt]         = ImVec4(1, 1, 1, 0.02f);
    c[ImGuiCol_TextLink]              = accentHi;
    c[ImGuiCol_TextSelectedBg]        = accentDim;
    c[ImGuiCol_DragDropTarget]        = accent;
    c[ImGuiCol_NavCursor]             = accent;
}
#endif

#if RAINFALL_DEV_MODE
} // namespace rainfall::dev

namespace rainfall::dev {
int shaderGetCacheSize();
int shaderGetCacheEntries(u64* outHashes, int maxEntries);
const char* shaderGetVertexSource(u64 hash);
const char* shaderGetFragmentSource(u64 hash);
void shaderGetCacheStats(u32* hits, u32* misses);
} // namespace rainfall::dev

namespace rainfall::texturecache {
u32 getSize();
}

namespace rainfall::dev {

#endif

#ifdef RAINFALL_HAS_IMGUI
} // namespace rainfall::dev

namespace rainfall::dev {
static void overlayLoadFont(ImGuiIO& io) {
    ImFontConfig fontCfg;
    fontCfg.FontDataOwnedByAtlas = false;
    ImFont* font = io.Fonts->AddFontFromMemoryCompressedBase85TTF(
        RobotoMedium_compressed_data_base85, 16.0f, &fontCfg);
    if (font)
        io.FontDefault = font;
}

static void applyPendingIniPath(bool loadFromDisk) {
    bool shouldApply = false;
    {
        std::lock_guard<std::mutex> lock(s_iniPathMutex);
        if (s_hasCustomIniPath && (!loadFromDisk || s_iniPathDirty)) {
            snprintf(s_activeIniPath, sizeof(s_activeIniPath), "%s", s_pendingIniPath);
            s_iniPathDirty = false;
            shouldApply = true;
        }
    }
    if (shouldApply && ImGui::GetCurrentContext() != nullptr) {
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = s_activeIniPath[0] ? s_activeIniPath : nullptr;
        if (loadFromDisk && io.IniFilename)
            ImGui::LoadIniSettingsFromDisk(io.IniFilename);
    }
}

static void overlayInitCommon() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    applyPendingIniPath(false);

    rainfall::dev::overlayLoadFont(io);
    applyTheme();
}

static void overlayInitFinish() {
    ImGuiSettingsHandler h = {};
    h.TypeName   = "RFDevOverlay";
    h.TypeHash   = ImHashStr("RFDevOverlay");
    h.ReadOpenFn = [](ImGuiContext*, ImGuiSettingsHandler*, const char*) -> void* { return (void*)1; };
    h.ReadLineFn = [](ImGuiContext*, ImGuiSettingsHandler*, void*, const char* line) {
        int v;
        if (sscanf(line, "ShowFPS=%d",  &v) == 1) s_showFPSCounter     = (v != 0);
        if (sscanf(line, "Detailed=%d", &v) == 1) s_fpsCounterDetailed = (v != 0);
    };
    h.WriteAllFn = [](ImGuiContext*, ImGuiSettingsHandler* handler, ImGuiTextBuffer* buf) {
        buf->appendf("[%s][Data]\n", handler->TypeName);
        buf->appendf("ShowFPS=%d\n",  (int)s_showFPSCounter);
        buf->appendf("Detailed=%d\n", (int)s_fpsCounterDetailed);
        buf->append("\n");
    };
    ImGui::AddSettingsHandler(&h);
    if (ImGui::GetIO().IniFilename)
        ImGui::LoadIniSettingsFromDisk(ImGui::GetIO().IniFilename);

    s_initialized.store(true, std::memory_order_release);
    rainfall::logging::info("dev", "Overlay initialized (F9=panels, `=console)");
}
}

namespace rainfall::dev {

#endif
} // namespace rainfall::dev


void rainfall::dev::overlayInit(SDL_GPUDevice* device, SDL_Window* window) {
    s_device = device;
    s_window = window;
    s_swapchainFormat = SDL_GetGPUSwapchainTextureFormat(device, window);

#ifdef RAINFALL_HAS_IMGUI
    rainfall::dev::overlayInitCommon();

    ImGui_ImplSDL3_InitForSDLGPU(window);
    ImGui_ImplSDLGPU3_InitInfo gpuInfo = {};
    gpuInfo.Device = device;
    gpuInfo.ColorTargetFormat = s_swapchainFormat;
    gpuInfo.MSAASamples = SDL_GPU_SAMPLECOUNT_1;
    ImGui_ImplSDLGPU3_Init(&gpuInfo);

    s_backend = rainfall::dev::OverlayBackend::SDLGPU;
    rainfall::dev::overlayInitFinish();
#endif
}

void rainfall::dev::overlayInitGL(SDL_Window* window) {
    s_window = window;

#if defined(RAINFALL_HAS_IMGUI) && HAS_OPENGL_BACKEND
    rainfall::dev::overlayInitCommon();

    ImGui_ImplSDL3_InitForOpenGL(window, nullptr);
    #if RAINFALL_USE_GLES3
    ImGui_ImplOpenGL3_Init("#version 300 es");
    #else
    ImGui_ImplOpenGL3_Init("#version 330 core");
    #endif

    s_backend = rainfall::dev::OverlayBackend::GL;
    rainfall::dev::overlayInitFinish();
#endif
}

void rainfall::dev::overlayShutdown() {
    if (!s_initialized.exchange(false, std::memory_order_acq_rel)) return;

    s_frameStarted = false;
    s_frameVisible = false;

#ifdef RAINFALL_HAS_IMGUI
    applyPendingIniPath(false);
    if (s_backend == rainfall::dev::OverlayBackend::GL) {
#if HAS_OPENGL_BACKEND
        ImGui_ImplOpenGL3_Shutdown();
#endif
    } else {
        ImGui_ImplSDLGPU3_Shutdown();
    }
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
#endif

    s_backend = rainfall::dev::OverlayBackend::None;
}

void rainfall::dev::overlayProcessEvent(SDL_Event* event) {
    if (!s_initialized.load(std::memory_order_acquire)) return;

    if (event->type == SDL_EVENT_KEY_DOWN) {
        if (event->key.key == SDLK_F9 && !event->key.repeat) {
            s_visible = !s_visible;
            return;
        }
        if (event->key.key == SDLK_GRAVE && !event->key.repeat) {
            rainfall::dev::consoleToggle();
            return;
        }
    }

    if (event->type == SDL_EVENT_TEXT_INPUT) {
        if (event->text.text[0] == '`' || event->text.text[0] == '~')
            return;
    }

#ifdef RAINFALL_HAS_IMGUI
    if (s_visible || rainfall::dev::consoleIsOpen()) {
        ImGui_ImplSDL3_ProcessEvent(event);
    }
#endif
}

namespace rainfall::dev {
static void overlayUpdateTiming() {
    static Uint64 lastCounter = 0;
    Uint64 freq = SDL_GetPerformanceFrequency();
    Uint64 now = SDL_GetPerformanceCounter();
    if (lastCounter != 0 && freq != 0) {
        s_deltaTime = (float)((double)(now - lastCounter) / (double)freq);
        if (s_deltaTime > 0.0f) {
            float instantFps = 1.0f / s_deltaTime;
            s_smoothedFps = s_smoothedFps == 0.0f
                ? instantFps
                : s_smoothedFps + (instantFps - s_smoothedFps) * 0.1f;
        }
    }
    lastCounter = now;
}

static void overlayNewFrameForBackend() {
    s_frameVisible = (s_visible || rainfall::dev::consoleIsOpen() || s_showFPSCounter || (s_showInputViewer && s_pinInputViewer));
    if (!s_frameVisible) {
        s_frameStarted = false;
        return;
    }

#ifdef RAINFALL_HAS_IMGUI
    if (s_backend != OverlayBackend::GL)
        ImGui_ImplSDLGPU3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    s_frameStarted = true;
#endif
}
} // namespace rainfall::dev


void rainfall::dev::overlayBeginFrame() {
    if (!s_initialized.load(std::memory_order_acquire)) return;

#ifdef RAINFALL_HAS_IMGUI
    applyPendingIniPath(true);
#endif

    rainfall::dev::overlayUpdateTiming();

    void (*frameCb)() = nullptr;
    {
        std::lock_guard<std::mutex> lock(s_hostCallbacksMutex);
        frameCb = s_hostFrameCallback;
    }
    if (frameCb)
        frameCb();

    rainfall::dev::overlayNewFrameForBackend();
}

void* rainfall::dev::overlayEndFrameUI() {
#ifdef RAINFALL_HAS_IMGUI
    if (!s_frameStarted) return nullptr;

    if (s_visible) {
        void (*overlayCb)() = nullptr;
        {
            std::lock_guard<std::mutex> lock(s_hostCallbacksMutex);
            overlayCb = s_hostOverlayCallback;
        }
        if (overlayCb)
            overlayCb();
    }

    if (s_visible) {
        drawMenuBar();
        for (const rainfall::dev::Panel& panel : s_panels) {
            if (*panel.visible) panel.draw(panel);
        }
    }

    drawFPSCounter();
    drawPinnedInputViewer();

    if (rainfall::dev::consoleIsOpen()) {
        rainfall::dev::consoleDrawImGui();
    }

    ImGui::Render();
    ImDrawData* drawData = ImGui::GetDrawData();
    if (!drawData) return nullptr;

    rainfall::dev::overlayUploadPendingTextures(drawData);

    if (drawData->TotalVtxCount == 0) return nullptr;

    ImDrawData* clone = IM_NEW(ImDrawData)();
    *clone = *drawData;
    clone->Textures = nullptr;
    clone->CmdLists.Data = nullptr;
    clone->CmdLists.Size = clone->CmdLists.Capacity = 0;
    for (int i = 0; i < drawData->CmdLists.Size; i++)
        clone->CmdLists.push_back(drawData->CmdLists[i]->CloneOutput());

    return clone;
#else
    return nullptr;
#endif
}

void rainfall::dev::overlayFreeDrawData(void* drawDataPtr) {
#ifdef RAINFALL_HAS_IMGUI
    ImDrawData* drawData = (ImDrawData*)drawDataPtr;
    if (!drawData) return;
    for (int i = 0; i < drawData->CmdLists.Size; i++)
        IM_DELETE(drawData->CmdLists[i]);
    IM_DELETE(drawData);
#endif
}

#ifdef RAINFALL_HAS_IMGUI

namespace rainfall::dev {
static void drawMenuBar() {
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("Rainfall")) {
            for (const rainfall::dev::Panel& panel : s_panels) {
                ImGui::MenuItem(panel.menuLabel, nullptr, panel.visible);
            }
            ImGui::Separator();
            ImGui::MenuItem("FPS Counter", nullptr, &s_showFPSCounter);
            if (s_showFPSCounter) {
                ImGui::MenuItem("  Detailed", nullptr, &s_fpsCounterDetailed);
            }
            ImGui::EndMenu();
        }
        void (*menuCb)() = nullptr;
        {
            std::lock_guard<std::mutex> lock(s_hostCallbacksMutex);
            menuCb = s_hostMenuCallback;
        }
        if (menuCb && ImGui::BeginMenu("Game")) {
            menuCb();
            ImGui::EndMenu();
        }

        if (g_rfBackend && g_rfBackend->name) {
            const char* driver = rainfall::renderer::getBackend();
            char backendBuf[64];
            if (driver && driver[0])
                snprintf(backendBuf, sizeof(backendBuf), "  |  %s: %s", g_rfBackend->name, driver);
            else
                snprintf(backendBuf, sizeof(backendBuf), "  |  %s", g_rfBackend->name);
            ImGui::TextUnformatted(backendBuf);

            char resBuf[32];
            snprintf(resBuf, sizeof(resBuf), "  |  %dx%d",
                     rainfall::renderer::getRenderWidth(), rainfall::renderer::getRenderHeight());
            ImGui::TextUnformatted(resBuf);
        }

        const rainfall::dev::Stats* st = rainfall::dev::statsGet();
        if (st) {
            char buf[128];
            snprintf(buf, sizeof(buf), "  |  F%u  D:%u  S:%u  VB:%.0f%%",
                     st->frameNumber, st->drawCalls, st->shaderSwitches, st->ringBufferUsagePercent);
            ImGui::TextUnformatted(buf);
        }

        ImGui::EndMainMenuBar();
    }
}

static void drawStatsPanel(const rainfall::dev::Panel& panel) {
    const rainfall::dev::Stats* stats = rainfall::dev::statsGet();
    if (!stats) return;

    if (beginPanel(panel)) {
        ImGui::Text("Frame: %u", stats->frameNumber);
        ImGui::Separator();

        ImGui::Columns(2, "statsCol", false);
        ImGui::SetColumnWidth(0, 180);
        ImGui::Text("Draw calls:");        ImGui::NextColumn(); ImGui::Text("%u", stats->drawCalls); ImGui::NextColumn();
        ImGui::Text("Sent to GPU:");       ImGui::NextColumn(); ImGui::Text("%u", stats->gpuCommands - stats->gpuCommandsMerged); ImGui::NextColumn();
        ImGui::Text("Merged:");     ImGui::NextColumn(); ImGui::Text("%u", stats->gpuCommandsMerged); ImGui::NextColumn();
        ImGui::Text("Shader switches:");  ImGui::NextColumn(); ImGui::Text("%u", stats->shaderSwitches); ImGui::NextColumn();
        ImGui::Text("Texture switches:"); ImGui::NextColumn(); ImGui::Text("%u", stats->textureSwitches); ImGui::NextColumn();
        ImGui::Text("Pipeline switches:");ImGui::NextColumn(); ImGui::Text("%u", stats->pipelineSwitches); ImGui::NextColumn();
        ImGui::Text("Shaders compiled:"); ImGui::NextColumn(); ImGui::Text("%u", stats->shadersCompiled); ImGui::NextColumn();
        ImGui::Columns(1);

        ImGui::Separator();
        ImGui::Text("Caches:");
        ImGui::Columns(2, "cacheCol", false);
        ImGui::SetColumnWidth(0, 180);

        u32 textureCacheSize = rainfall::texturecache::getSize();
        ImGui::Text("Texture cache:"); ImGui::NextColumn();
        ImGui::Text("%u entries", textureCacheSize); ImGui::NextColumn();

        int shaderCacheSize = rainfall::dev::shaderGetCacheSize();
        u32 shaderHits = 0, shaderMisses = 0;
        rainfall::dev::shaderGetCacheStats(&shaderHits, &shaderMisses);
        u32 shaderTotal = shaderHits + shaderMisses;
        float shaderHitRate = shaderTotal > 0 ? (float)shaderHits / (float)shaderTotal * 100.0f : 0.0f;
        ImGui::Text("Shader cache:"); ImGui::NextColumn();
        ImGui::Text("%d entries (%.1f%% hit rate)", shaderCacheSize, shaderHitRate); ImGui::NextColumn();
        ImGui::Columns(1);

        ImGui::Separator();
        ImGui::Text("Vertex buffer:");
        ImGui::ProgressBar(stats->ringBufferUsagePercent / 100.0f, ImVec2(-1, 0),
                           nullptr);
        ImGui::Text("%u bytes (%.1f%%)", stats->vertexBytesUsed, stats->ringBufferUsagePercent);

        ImGui::Text("Uniform buffer:");
        ImGui::ProgressBar(stats->uniformBufferUsagePercent / 100.0f, ImVec2(-1, 0),
                           nullptr);
        ImGui::Text("%u bytes (%.1f%%)", stats->uniformBytesUsed, stats->uniformBufferUsagePercent);

        if (stats->validationErrors > 0)
            ImGui::TextColored(ImVec4(1,0.3f,0.3f,1), "ERRORS: %u", stats->validationErrors);
        if (stats->validationWarnings > 0)
            ImGui::TextColored(ImVec4(1,1,0.3f,1), "WARNINGS: %u", stats->validationWarnings);

        ImGui::Separator();
        ImGui::PlotLines("##Draws", stats->drawCallHistory, rainfall::dev::kStatsHistorySize,
                         stats->historyIndex % rainfall::dev::kStatsHistorySize, "Draw calls", 0, 2000, ImVec2(-1, 50));
        ImGui::PlotLines("##VBytes", stats->vertexBytesHistory, rainfall::dev::kStatsHistorySize,
                         stats->historyIndex % rainfall::dev::kStatsHistorySize, "VB bytes", 0, 0, ImVec2(-1, 50));
        ImGui::PlotLines("##ShaderSwitches", stats->shaderSwitchHistory, rainfall::dev::kStatsHistorySize,
                         stats->historyIndex % rainfall::dev::kStatsHistorySize, "Shader switches", 0, 0, ImVec2(-1, 50));
    }
    ImGui::End();
}

static void drawTweakerPanel(const rainfall::dev::Panel& panel) {
    rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (!ov) return;

    if (beginPanel(panel)) {
        if (ImGui::Button("Reset All")) rainfall::dev::tweakerReset();
        ImGui::SameLine();
        if (ov->freezeFrame)
            ImGui::TextColored(ImVec4(1,0.3f,0.3f,1), "FROZEN");

        if (ImGui::CollapsingHeader("Render Overrides", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Checkbox("Wireframe",       &ov->forceWireframe);
            ImGui::Checkbox("No textures",     &ov->forceNoTextures);
            ImGui::Checkbox("No blending",     &ov->forceNoBlend);
            ImGui::Checkbox("No depth",        &ov->forceNoDepthTest);
            ImGui::Checkbox("No culling",      &ov->forceNoCull);
            ImGui::Checkbox("No alpha test",   &ov->forceNoAlphaTest);
        }

        if (ImGui::CollapsingHeader("Output View")) {
            static const char* views[] = {"Normal", "Depth", "Overdraw"};
            ImGui::Combo("View", &ov->outputView, views, 3);
            if (ov->outputView == 2)
                ImGui::TextDisabled("Each draw adds a fixed amount. Brighter means more overdraw.");
        }

        if (ImGui::CollapsingHeader("Texture Sampling")) {
            static const char* filters[] = {"Game", "Nearest", "Bilinear", "Trilinear"};
            ImGui::Combo("Filter", &ov->filterMode, filters, 4);
            ImGui::SliderFloat("LOD bias", &ov->lodBias, -4.0f, 4.0f, "%.2f");
            static const char* anisoNames[] = {"Game", "1x", "2x", "4x", "8x", "16x"};
            static const int anisoValues[] = {0, 1, 2, 4, 8, 16};
            int anisoIndex = 0;
            for (int i = 0; i < 6; i++)
                if (anisoValues[i] == ov->anisoOverride) anisoIndex = i;
            if (ImGui::Combo("Anisotropy", &anisoIndex, anisoNames, 6))
                ov->anisoOverride = anisoValues[anisoIndex];
            ImGui::TextDisabled("Paletted textures keep their own filtering.");
        }

        if (ImGui::CollapsingHeader("Render State")) {
            static const char* blendFactors[] = {"Game", "Zero", "One", "Src color", "Inv src color",
                                                 "Src alpha", "Inv src alpha", "Dst alpha", "Inv dst alpha"};
            static const char* depthFuncs[] = {"Game", "Never", "Less", "Equal", "LEqual", "Greater", "NEqual", "GEqual", "Always"};
            static const char* cullModes[] = {"Game", "None", "Front", "Back", "All"};
            int src = ov->overrideBlendSrc + 1;
            int dst = ov->overrideBlendDst + 1;
            int depth = ov->overrideDepthFunc + 1;
            int cull = ov->overrideCullMode + 1;
            if (ImGui::Combo("Blend source", &src, blendFactors, 9)) ov->overrideBlendSrc = src - 1;
            if (ImGui::Combo("Blend dest", &dst, blendFactors, 9)) ov->overrideBlendDst = dst - 1;
            if (ImGui::Combo("Depth func", &depth, depthFuncs, 9)) ov->overrideDepthFunc = depth - 1;
            if (ImGui::Combo("Cull mode", &cull, cullModes, 5)) ov->overrideCullMode = cull - 1;
        }

        if (ImGui::CollapsingHeader("Draw Stepper")) {
            if (!rainfall::dev::frameSnapshotActive()) {
                if (rainfall::dev::frameSnapshotPending()) {
                    ImGui::TextDisabled("Capturing the next frame...");
                } else if (ImGui::Button("Capture frame")) {
                    rainfall::dev::frameSnapshotRequest();
                }
            } else {
                if (ImGui::Button("Release frame")) {
                    rainfall::dev::frameSnapshotRelease();
                    ov->stopAfterDraw = -1;
                    ov->onlyDraw = -1;
                }
                ImGui::SameLine();
                if (ImGui::Button("Recapture")) rainfall::dev::frameSnapshotRequest();

                const int drawCount = (int)rainfall::dev::frameSnapshotDrawCount();
                const int lastDraw = drawCount > 0 ? drawCount - 1 : 0;
                ImGui::Text("Captured frame: %d draws", drawCount);

                bool stopOn = ov->stopAfterDraw >= 0;
                if (ImGui::Checkbox("Stop after draw", &stopOn))
                    ov->stopAfterDraw = stopOn ? lastDraw : -1;
                if (stopOn) {
                    ImGui::SliderInt("##stopAfter", &ov->stopAfterDraw, 0, lastDraw);
                    if (ImGui::Button("<")) ov->stopAfterDraw = ov->stopAfterDraw > 0 ? ov->stopAfterDraw - 1 : 0;
                    ImGui::SameLine();
                    if (ImGui::Button(">")) ov->stopAfterDraw = ov->stopAfterDraw < lastDraw ? ov->stopAfterDraw + 1 : lastDraw;
                    ImGui::SameLine();
                    ImGui::Text("%d of %d", ov->stopAfterDraw + 1, drawCount);
                }

                bool onlyOn = ov->onlyDraw >= 0;
                if (ImGui::Checkbox("Only draw", &onlyOn))
                    ov->onlyDraw = onlyOn ? (stopOn ? ov->stopAfterDraw : 0) : -1;
                if (onlyOn)
                    ImGui::SliderInt("##onlyDraw", &ov->onlyDraw, 0, lastDraw);

                const int infoIndex = onlyOn ? ov->onlyDraw : (stopOn ? ov->stopAfterDraw : -1);
                rainfall::gpu::DrawCommand info = {};
                if (infoIndex >= 0 && rainfall::dev::frameSnapshotGetDraw((u32)infoIndex, &info)) {
                    ImGui::Separator();
                    ImGui::Text("Draw %d: %u vertices, primitive %u, %u textures", infoIndex, info.vertexCount,
                                (unsigned)info.primitiveType, (unsigned)info.numTexBindings);
                    ImGui::Text("Shader 0x%016llX", (unsigned long long)info.shaderHash);
                    ImGui::Text("Blend mode %u (src %u, dst %u)", (unsigned)info.renderState.blendMode,
                                (unsigned)info.renderState.srcFactor, (unsigned)info.renderState.dstFactor);
                    ImGui::Text("Depth test %u, write %u, func %u", (unsigned)info.renderState.depthTest,
                                (unsigned)info.renderState.depthWrite, (unsigned)info.renderState.depthFunc);
                }
            }
        }

        if (ImGui::CollapsingHeader("Frame Control")) {
            ImGui::Checkbox("FPS count (terminal)", &ov->outputFPS);
            ImGui::Checkbox("Freeze frame", &ov->freezeFrame);
            if (ov->freezeFrame) {
                ImGui::TextColored(ImVec4(1,0.5f,0,1), "Game rendering is frozen!");
                ImGui::TextWrapped("Disable to resume. The game still runs, but draw commands are discarded.");
            }
        }
    }
    ImGui::End();
}

static void drawLogPanel(const rainfall::dev::Panel& panel) {
    if (beginPanel(panel)) {
        static const char* catNames[] = {
            "GX", "TEV", "TEX", "PIPE", "DRAW",
            "PERF", "VALID", "CRASH", "CAPT", "TWEAK"
        };

        for (int i = 0; i < rainfall::toUnderlying(rainfall::dev::LogCategory::Count); i++) {
            bool enabled = rainfall::dev::isCategoryEnabled((rainfall::dev::LogCategory)i);
            if (ImGui::Checkbox(catNames[i], &enabled))
                rainfall::dev::setCategoryEnabled((rainfall::dev::LogCategory)i, enabled);
            if (i < rainfall::toUnderlying(rainfall::dev::LogCategory::Count) - 1) ImGui::SameLine();
        }

        ImGui::Separator();

        u32 count = 0, head = 0;
        const rainfall::dev::LogEntry* ring = rainfall::dev::getLogRing(&count, &head);
        if (ring && count > 0) {
            u32 cap = 0;
            rainfall::dev::getLogRing(&cap, nullptr);
            u32 showCount = count < 200 ? count : 200;
            u32 start = head >= showCount ? head - showCount : 0;

            ImGui::BeginChild("LogScroll", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
            for (u32 i = start; i < head && i < start + showCount; i++) {
                u32 idx = i % cap;
                const rainfall::dev::LogEntry* e = &ring[idx];
                if (!rainfall::dev::isCategoryEnabled(e->category)) continue;
                ImVec4 color(0.85f, 0.85f, 0.85f, 1.0f);
                if (e->level == rainfall::LogLevel::Error) color = ImVec4(1,0.3f,0.3f,1);
                else if (e->level == rainfall::LogLevel::Warn) color = ImVec4(1,1,0.3f,1);
                else if (e->level == rainfall::LogLevel::Debug) color = ImVec4(0.5f,0.5f,0.5f,1);
                ImGui::TextColored(color, "[F%u D%u] %s", e->frameNumber, e->drawCallIndex, e->message);
            }
            if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
                ImGui::SetScrollHereY(1.0f);
            ImGui::EndChild();
        }
    }
    ImGui::End();
}

static const char* gxTexFmtStr(u32 fmt) {
    switch (fmt) {
        case 0: return "I4";     case 1: return "I8";     case 2: return "IA4";
        case 3: return "IA8";    case 4: return "RGB565";  case 5: return "RGB5A3";
        case 6: return "RGBA8";  case 8: return "CI4";    case 9: return "CI8";
        case 10: return "CI14X2"; case 14: return "CMPR";
        default: return "???";
    }
}

static void drawGXStatePanel(const rainfall::dev::Panel& panel) {
    const rainfall::gx::State& g_gxState = *rainfall::gx::getDevice().SubmitState();

    if (beginPanel(panel)) {
        if (ImGui::CollapsingHeader("TEV Pipeline", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Text("Active stages: %u", g_gxState.numTevStages);
            for (int i = 0; i < g_gxState.numTevStages && i < 16; i++) {
                char label[32];
                snprintf(label, sizeof(label), "Stage %d", i);
                if (ImGui::TreeNode(label)) {
                    const rainfall::TevStage* s = &g_gxState.tevStages[i];
                    ImGui::Text("TexMap: %d  TexCoord: %d  Channel: %d",
                                (int)s->texMapId, (int)s->texCoordId, (int)s->channelId);
                    ImGui::Text("Color: in(%u,%u,%u,%u) op=%u bias=%u scale=%u out=%u",
                                (u32)s->colorIn.a, (u32)s->colorIn.b, (u32)s->colorIn.c, (u32)s->colorIn.d,
                                (u32)s->colorOp.op, (u32)s->colorOp.bias, (u32)s->colorOp.scale, (u32)s->colorOp.outReg);
                    ImGui::Text("Alpha: in(%u,%u,%u,%u) op=%u bias=%u scale=%u out=%u",
                                (u32)s->alphaIn.a, (u32)s->alphaIn.b, (u32)s->alphaIn.c, (u32)s->alphaIn.d,
                                (u32)s->alphaOp.op, (u32)s->alphaOp.bias, (u32)s->alphaOp.scale, (u32)s->alphaOp.outReg);
                    ImGui::Text("KCSel: %u  KASel: %u  RasSwap: %u  TexSwap: %u",
                                (u32)s->kcSel, (u32)s->kaSel, (u32)s->rasSwap, (u32)s->texSwap);
                    ImGui::TreePop();
                }
            }
        }

        if (ImGui::CollapsingHeader("Textures")) {
            ImGui::Text("Active texGens: %u", g_gxState.numTexGens);
            for (int i = 0; i < 8; i++) {
                if (!g_gxState.textures[i].valid) continue;
                const rainfall::TexObjState* t = &g_gxState.textures[i];
                ImGui::Text("[%d] %s %ux%u gpu=%s data=%p",
                            i, gxTexFmtStr(t->format), t->width, t->height,
                            t->gpuTexture ? "yes" : "NO", t->data);
            }
        }

        if (ImGui::CollapsingHeader("Blend / Depth / Cull")) {
            static const char* blendModes[] = {"NONE","BLEND","LOGIC","SUBTRACT"};
            static const char* cullModes[] = {"NONE","FRONT","BACK","ALL"};
            static const char* cmpFuncs[] = {"NEVER","LESS","EQUAL","LEQUAL","GREATER","NEQUAL","GEQUAL","ALWAYS"};

            u8 bm = (u8)g_gxState.blend.mode;
            u8 cm = (u8)g_gxState.cullMode;
            u8 df = (u8)g_gxState.zMode.func;
            ImGui::Text("Blend: %s (src=%u dst=%u)", bm < 4 ? blendModes[bm] : "???",
                        (u32)g_gxState.blend.srcFactor, (u32)g_gxState.blend.dstFactor);
            ImGui::Text("Depth: test=%s func=%s write=%s",
                        g_gxState.zMode.enable ? "ON" : "OFF",
                        df < 8 ? cmpFuncs[df] : "???",
                        g_gxState.zMode.updateEnable ? "ON" : "OFF");
            ImGui::Text("Cull: %s", cm < 4 ? cullModes[cm] : "???");
            ImGui::Text("Color write: %s  Alpha write: %s",
                        g_gxState.colorUpdate ? "ON" : "OFF",
                        g_gxState.alphaUpdate ? "ON" : "OFF");
        }

        if (ImGui::CollapsingHeader("Lighting")) {
            ImGui::Text("Channels: %u", g_gxState.numChans);
            for (int i = 0; i < 4; i++) {
                const rainfall::ChannelConfig* ch = &g_gxState.channelConfig[i];
                if (!ch->lightingEnabled && ch->lightMask == 0) continue;
                ImGui::Text("Chan %d: lit=%s mask=0x%02X diff=%u attn=%u matSrc=%u ambSrc=%u",
                            i, ch->lightingEnabled ? "ON" : "OFF", ch->lightMask,
                            (u32)ch->diffFn, (u32)ch->attnFn, (u32)ch->matSrc, (u32)ch->ambSrc);
            }
            ImGui::Text("Mat colors: (%u,%u,%u,%u) (%u,%u,%u,%u)",
                        g_gxState.chanMatColor[0].r, g_gxState.chanMatColor[0].g,
                        g_gxState.chanMatColor[0].b, g_gxState.chanMatColor[0].a,
                        g_gxState.chanMatColor[1].r, g_gxState.chanMatColor[1].g,
                        g_gxState.chanMatColor[1].b, g_gxState.chanMatColor[1].a);
            ImGui::Text("Amb colors: (%u,%u,%u,%u) (%u,%u,%u,%u)",
                        g_gxState.chanAmbColor[0].r, g_gxState.chanAmbColor[0].g,
                        g_gxState.chanAmbColor[0].b, g_gxState.chanAmbColor[0].a,
                        g_gxState.chanAmbColor[1].r, g_gxState.chanAmbColor[1].g,
                        g_gxState.chanAmbColor[1].b, g_gxState.chanAmbColor[1].a);
        }

        if (ImGui::CollapsingHeader("Fog")) {
            ImGui::Text("Type: %u", (u32)g_gxState.fog.type);
            if (g_gxState.fog.type != 0) {
                ImGui::Text("Start: %.1f  End: %.1f", g_gxState.fog.startZ, g_gxState.fog.endZ);
                ImGui::Text("Near: %.1f  Far: %.1f", g_gxState.fog.nearZ, g_gxState.fog.farZ);
                ImGui::Text("Color: (%.2f, %.2f, %.2f, %.2f)",
                            g_gxState.fog.color.r, g_gxState.fog.color.g,
                            g_gxState.fog.color.b, g_gxState.fog.color.a);
            }
        }

        if (ImGui::CollapsingHeader("Viewport / Scissor")) {
            ImGui::Text("VP: %.0f,%.0f %.0fx%.0f (depth %.3f-%.3f)",
                        g_gxState.vpLeft, g_gxState.vpTop, g_gxState.vpWidth, g_gxState.vpHeight,
                        g_gxState.vpNearZ, g_gxState.vpFarZ);
            ImGui::Text("Scissor: %u,%u %ux%u",
                        g_gxState.scissorLeft, g_gxState.scissorTop,
                        g_gxState.scissorWidth, g_gxState.scissorHeight);
        }

        if (ImGui::CollapsingHeader("Matrices")) {
            ImGui::Text("Current PnMtx: %u", g_gxState.currentPnMtx);
            u32 idx = g_gxState.currentPnMtx;
            if (idx < rainfall::gx::kPnmtx) {
                const f32 (*mv)[4] = g_gxState.pnMtx[idx].pos;
                ImGui::Text("ModelView:");
                for (int r = 0; r < 3; r++)
                    ImGui::Text("  [%.3f  %.3f  %.3f  %.3f]", mv[r][0], mv[r][1], mv[r][2], mv[r][3]);
            }
            ImGui::Text("Projection:");
            const f32 (*pr)[4] = (const f32(*)[4])g_gxState.projection;
            for (int r = 0; r < 4; r++)
                ImGui::Text("  [%.3f  %.3f  %.3f  %.3f]", pr[r][0], pr[r][1], pr[r][2], pr[r][3]);

            int validTexMtx = 0;
            for (int i = 0; i < rainfall::gx::kTexmtx; i++)
                if (g_gxState.texMtxValid[i]) validTexMtx++;
            ImGui::Text("Valid TexMtx: %d / %d", validTexMtx, rainfall::gx::kTexmtx);
        }

        if (ImGui::CollapsingHeader("TEV Registers")) {
            for (int i = 0; i < 4; i++) {
                ImGui::Text("TevReg[%d]: (%d, %d, %d, %d)", i,
                            g_gxState.tevRegs[i].r, g_gxState.tevRegs[i].g,
                            g_gxState.tevRegs[i].b, g_gxState.tevRegs[i].a);
            }
            for (int i = 0; i < 4; i++) {
                ImGui::Text("KColor[%d]: (%u, %u, %u, %u)", i,
                            g_gxState.tevKColors[i].r, g_gxState.tevKColors[i].g,
                            g_gxState.tevKColors[i].b, g_gxState.tevKColors[i].a);
            }
        }

        if (ImGui::CollapsingHeader("Dirty Flags")) {
            u32 d = g_gxState.dirtyFlags;
            ImGui::Text("Raw: 0x%04X", d);
            if (d & rainfall::gx::dirty::Tev)      ImGui::SameLine(); ImGui::TextColored(d & rainfall::gx::dirty::Tev ? ImVec4(1,1,0,1) : ImVec4(0.3f,0.3f,0.3f,1), "TEV");
            ImGui::SameLine(); ImGui::TextColored(d & rainfall::gx::dirty::Texture ? ImVec4(1,1,0,1) : ImVec4(0.3f,0.3f,0.3f,1), "TEX");
            ImGui::SameLine(); ImGui::TextColored(d & rainfall::gx::dirty::Blend ? ImVec4(1,1,0,1) : ImVec4(0.3f,0.3f,0.3f,1), "BLEND");
            ImGui::SameLine(); ImGui::TextColored(d & rainfall::gx::dirty::Vertex ? ImVec4(1,1,0,1) : ImVec4(0.3f,0.3f,0.3f,1), "VTX");
            ImGui::SameLine(); ImGui::TextColored(d & rainfall::gx::dirty::Matrix ? ImVec4(1,1,0,1) : ImVec4(0.3f,0.3f,0.3f,1), "MTX");
            ImGui::SameLine(); ImGui::TextColored(d & rainfall::gx::dirty::Viewport ? ImVec4(1,1,0,1) : ImVec4(0.3f,0.3f,0.3f,1), "VP");
            ImGui::SameLine(); ImGui::TextColored(d & rainfall::gx::dirty::Lighting ? ImVec4(1,1,0,1) : ImVec4(0.3f,0.3f,0.3f,1), "LIT");
        }
    }
    ImGui::End();
}

static void drawTexturePackPanel(const rainfall::dev::Panel& panel) {
    if (beginPanel(panel)) {
        bool enabled = rainfall::texpack::isEnabled() != 0;
        if (ImGui::Checkbox("Enable texture packs", &enabled))
            rainfall::texpack::setEnabled(enabled);

        bool dump = rainfall::texpack::isDumpEnabled() != 0;
        if (ImGui::Checkbox("Dump textures", &dump))
            rainfall::texpack::setDumpEnabled(dump);

        bool scanning = rainfall::texpack::isScanning();
        ImGui::BeginDisabled(scanning);
        if (ImGui::Button("Rescan")) {
            rainfall::texpack::rescanAsync();
            scanning = rainfall::texpack::isScanning();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        const std::vector<rainfall::texpack::PackInfo> packs = rainfall::texpack::listPacks();
        u32 totalTextures = 0;
        for (const rainfall::texpack::PackInfo& pack : packs)
            totalTextures += pack.textureCount;
        if (scanning)
            ImGui::TextDisabled("Scanning...");
        else
            ImGui::Text("%u pack(s), %u texture(s)", (unsigned)packs.size(), (unsigned)totalTextures);

        ImGui::Separator();
        const ImVec4 disabledColor = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
        for (const rainfall::texpack::PackInfo& pack : packs) {
            if (pack.enabled) {
                ImGui::BulletText("%s", pack.name.c_str());
            } else {
                ImGui::PushStyleColor(ImGuiCol_Text, disabledColor);
                ImGui::BulletText("%s (disabled)", pack.name.c_str());
                ImGui::PopStyleColor();
            }
        }

        const std::string root = rainfall::texpack::copyRootDir();
        if (!root.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, disabledColor);
            ImGui::TextWrapped("%s", root.c_str());
            ImGui::PopStyleColor();
        }

        if (ImGui::CollapsingHeader("Mipmaps")) {
            rainfall::texpack::MipPolicy policy = rainfall::texpack::getMipPolicy();
            bool changed = false;
            changed |= ImGui::Checkbox("Disable mips on pack textures", &policy.disableMips);
            bool forceOn = policy.forceLevel >= 0;
            if (ImGui::Checkbox("Force one mip level", &forceOn)) {
                policy.forceLevel = forceOn ? 0 : -1;
                changed = true;
            }
            if (forceOn) {
                int level = policy.forceLevel;
                if (ImGui::SliderInt("Level", &level, 0, 12)) {
                    policy.forceLevel = level;
                    changed = true;
                }
            }
            if (changed) rainfall::texpack::setMipPolicy(policy);

            rainfall::texpack::MipStats ms;
            rainfall::texpack::getMipStats(&ms);
            ImGui::Separator();
            if (ms.total == 0)
                ImGui::TextDisabled("No pack textures loaded.");
            else if (ms.withMips == 0)
                ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "None of the %u loaded pack textures have mips.", ms.total);
            else
                ImGui::Text("%u of %u loaded pack textures have mips.", ms.withMips, ms.total);
        }
    }
    ImGui::End();
}

static const char* gpuFormatName(u8 fmt) {
    switch (fmt) {
        case rainfall::texturecache::kFmtR8: return "R8";
        case rainfall::texturecache::kFmtRg8: return "RG8";
        default: return "RGBA8";
    }
}

static double bytesToMiB(u64 bytes) {
    return (double)bytes / (1024.0 * 1024.0);
}

static void drawTextureMemoryPanel(const rainfall::dev::Panel& panel) {
    if (beginPanel(panel)) {
        static rainfall::texturecache::CacheStats s_stats = {};
        static double s_lastRefresh = -1.0;
        const double now = ImGui::GetTime();
        if (s_lastRefresh < 0.0 || now - s_lastRefresh > 0.5) {
            rainfall::texturecache::collectStats(&s_stats);
            s_lastRefresh = now;
        }
        const rainfall::texturecache::CacheStats& st = s_stats;
        ImGui::Text("Cached textures: %u", st.entries);
        ImGui::Text("GPU memory: %.2f MiB", bytesToMiB(st.gpuBytes));
        if (st.overrideEntries > 0)
            ImGui::TextDisabled("%u texture pack entries (sizes estimated)", st.overrideEntries);

        ImGui::Separator();
        ImGui::Text("By GPU format");
        if (ImGui::BeginTable("##gpufmt", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Format");
            ImGui::TableSetupColumn("Count");
            ImGui::TableSetupColumn("MiB");
            ImGui::TableHeadersRow();
            for (u8 f = 0; f < 3; f++) {
                const rainfall::texturecache::FormatStat& s = st.byGpuFormat[f];
                if (!s.count) continue;
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(gpuFormatName(f));
                ImGui::TableNextColumn(); ImGui::Text("%u", s.count);
                ImGui::TableNextColumn(); ImGui::Text("%.2f", bytesToMiB(s.gpuBytes));
            }
            ImGui::EndTable();
        }

        ImGui::Separator();
        ImGui::Text("By GX format");
        if (ImGui::BeginTable("##gxfmt", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Format");
            ImGui::TableSetupColumn("Count");
            ImGui::TableSetupColumn("MiB");
            ImGui::TableHeadersRow();
            for (u32 f = 0; f < 16; f++) {
                const rainfall::texturecache::FormatStat& s = st.byGxFormat[f];
                if (!s.count) continue;
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(gxTexFmtStr(f));
                ImGui::TableNextColumn(); ImGui::Text("%u", s.count);
                ImGui::TableNextColumn(); ImGui::Text("%.2f", bytesToMiB(s.gpuBytes));
            }
            ImGui::EndTable();
        }

        ImGui::Separator();
        ImGui::Text("Largest textures");
        if (ImGui::BeginTable("##toptex", 6, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Size");
            ImGui::TableSetupColumn("GX");
            ImGui::TableSetupColumn("GPU");
            ImGui::TableSetupColumn("Mips");
            ImGui::TableSetupColumn("MiB");
            ImGui::TableSetupColumn("Data");
            ImGui::TableHeadersRow();
            for (u32 i = 0; i < st.topCount; i++) {
                const rainfall::texturecache::LargeTexture& t = st.top[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::Text("%ux%u", t.width, t.height);
                ImGui::TableNextColumn(); ImGui::TextUnformatted(gxTexFmtStr(t.gxFormat));
                ImGui::TableNextColumn();
                ImGui::Text("%s%s", gpuFormatName(t.gpuFormat), t.indexed ? " (index)" : t.isOverride ? " (pack)" : "");
                ImGui::TableNextColumn(); ImGui::Text("%u", t.levels);
                ImGui::TableNextColumn(); ImGui::Text("%.2f", bytesToMiB(t.gpuBytes));
                ImGui::TableNextColumn(); ImGui::Text("%p", (void*)t.sourceAddr);
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

static void drawShaderPanel(const rainfall::dev::Panel& panel) {
    if (beginPanel(panel)) {
        int cacheSize = rainfall::dev::shaderGetCacheSize();
        u32 hits = 0, misses = 0;
        rainfall::dev::shaderGetCacheStats(&hits, &misses);
        ImGui::Text("Cached shaders: %d  (hits: %u  misses: %u)", cacheSize, hits, misses);
        ImGui::Separator();

        static u64 s_selectedHash = 0;
        static u64 s_shaderHashes[256];
        static int s_numHashes = 0;
        static bool s_showVS = true;

        if (ImGui::Button("Refresh list")) {
            s_numHashes = rainfall::dev::shaderGetCacheEntries(s_shaderHashes, 256);
        }

        ImGui::BeginChild("ShaderList", ImVec2(160, -1), true);
        for (int i = 0; i < s_numHashes; i++) {
            char label[32];
            snprintf(label, sizeof(label), "%04X..%04X",
                     (u32)(s_shaderHashes[i] >> 48),
                     (u32)(s_shaderHashes[i] & 0xFFFF));
            if (ImGui::Selectable(label, s_selectedHash == s_shaderHashes[i])) {
                s_selectedHash = s_shaderHashes[i];
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("0x%016llX", (unsigned long long)s_shaderHashes[i]);
            }
        }
        ImGui::EndChild();

        ImGui::SameLine();

        ImGui::BeginChild("ShaderSource", ImVec2(0, -1));
        if (s_selectedHash != 0) {
            ImGui::Text("Hash: 0x%016llX", (unsigned long long)s_selectedHash);


            if (ImGui::RadioButton("Vertex", s_showVS)) s_showVS = true;
            ImGui::SameLine();
            if (ImGui::RadioButton("Fragment", !s_showVS)) s_showVS = false;

            ImGui::Separator();

            const char* src = s_showVS ?
                rainfall::dev::shaderGetVertexSource(s_selectedHash) :
                rainfall::dev::shaderGetFragmentSource(s_selectedHash);
            if (src) {
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.05f, 0.05f, 0.08f, 1.0f));
                ImGui::BeginChild("SourceScroll", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
                ImGui::PushFont(nullptr);
                ImGui::TextUnformatted(src);
                ImGui::PopFont();
                ImGui::EndChild();
                ImGui::PopStyleColor();
            } else {
                ImGui::TextColored(ImVec4(1,0.5f,0,1), "No source available");
            }
        } else {
            ImGui::TextColored(ImVec4(0.5f,0.5f,0.5f,1), "Select a shader from the list");
            ImGui::TextWrapped("Click 'Refresh list' to load shader cache entries.");
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

static const ImU32 kInputColGrey   = IM_COL32(150, 150, 154, 255);
static const ImU32 kInputColGreen  = IM_COL32(24, 150, 36, 255);
static const ImU32 kInputColBlue   = IM_COL32(52, 52, 224, 255);
static const ImU32 kInputColYellow = IM_COL32(214, 148, 10, 255);
static const ImU32 kInputColRed    = IM_COL32(236, 22, 30, 255);
static const ImU32 kInputColLit    = IM_COL32(255, 255, 255, 255);

static ImU32 inputLit(ImU32 c) {
    ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(v.x * 0.55f + 0.45f, v.y * 0.55f + 0.45f, v.z * 0.55f + 0.45f, 1.0f));
}

static void drawInputRing(ImDrawList* dl, ImVec2 c, float r, ImU32 color, bool down) {
    if (down) dl->AddCircleFilled(c, r, color, 28);
    dl->AddCircle(c, r, down ? inputLit(color) : color, 28, 3.0f);
}

static void drawInputBar(ImDrawList* dl, ImVec2 a, float w, float h, ImU32 color, float amount) {
    const bool fromRight = w < 0.0f;
    if (fromRight) { a.x += w; w = -w; }
    ImVec2 b(a.x + w, a.y + h);
    if (amount > 0.01f) {
        ImVec2 fa = fromRight ? ImVec2(b.x - w * amount, a.y) : a;
        ImVec2 fb = fromRight ? b : ImVec2(a.x + w * amount, b.y);
        dl->AddRectFilled(fa, fb, color, h * 0.5f);
    }
    dl->AddRect(a, b, amount > 0.01f ? inputLit(color) : color, h * 0.5f, 0, 3.0f);
}

static const float kInputScale = 0.6f;
static ImVec2 s_inputDiagramPos = ImVec2(-1.0f, -1.0f);

static void drawInputStickGate(ImDrawList* dl, ImVec2 c, float gate, float knob, float sx, float sy, ImU32 color, bool octagon) {
    if (octagon) {
        const int sides = 9;
        ImVec2 pts[sides];
        for (int i = 0; i < sides; i++) {
            float ang = (float)i * 6.2831853f / (float)sides - 1.5707963f;
            pts[i] = ImVec2(c.x + cosf(ang) * gate, c.y + sinf(ang) * gate);
        }
        dl->AddPolyline(pts, sides, color, ImDrawFlags_Closed, 2.5f);
    } else {
        dl->AddCircle(c, gate, color, 32, 2.5f);
    }
    ImVec2 k(c.x + sx * (gate - knob), c.y - sy * (gate - knob));
    bool active = sx * sx + sy * sy > 0.01f;
    if (active) dl->AddCircleFilled(k, knob, (color & 0x00FFFFFF) | 0x66000000, 32);
    dl->AddCircle(k, knob, active ? inputLit(color) : color, 32, 2.5f);
}

static void drawInputArcButton(ImDrawList* dl, ImVec2 center, float radius, float thickness, float deg0, float deg1, ImU32 color, bool down) {
    const int steps = 12, capSteps = 6;
    const float rad = 0.0174532925f, half = thickness * 0.5f;
    const float dir = deg1 > deg0 ? 1.0f : -1.0f;
    ImVec2 pts[2 * (steps + 1) + 2 * (capSteps + 1)];
    int n = 0;
    auto onArc = [&](float a, float r) { return ImVec2(center.x + cosf(a * rad) * r, center.y + sinf(a * rad) * r); };

    for (int i = 0; i <= steps; i++) pts[n++] = onArc(deg0 + (deg1 - deg0) * (float)i / (float)steps, radius + half);

    {
        float a = deg1 * rad;
        ImVec2 m = onArc(deg1, radius);
        ImVec2 r(cosf(a), sinf(a)), t(-sinf(a) * dir, cosf(a) * dir);
        for (int i = 1; i < capSteps; i++) {
            float phi = 3.1415927f * (float)i / (float)capSteps;
            pts[n++] = ImVec2(m.x + (r.x * cosf(phi) + t.x * sinf(phi)) * half, m.y + (r.y * cosf(phi) + t.y * sinf(phi)) * half);
        }
    }

    for (int i = steps; i >= 0; i--) pts[n++] = onArc(deg0 + (deg1 - deg0) * (float)i / (float)steps, radius - half);

    {
        float a = deg0 * rad;
        ImVec2 m = onArc(deg0, radius);
        ImVec2 r(cosf(a), sinf(a)), t(-sinf(a) * dir, cosf(a) * dir);
        for (int i = 1; i < capSteps; i++) {
            float phi = 3.1415927f * (float)i / (float)capSteps;
            pts[n++] = ImVec2(m.x - (r.x * cosf(phi) + t.x * sinf(phi)) * half, m.y - (r.y * cosf(phi) + t.y * sinf(phi)) * half);
        }
    }

    if (down) dl->AddConcavePolyFilled(pts, n, color);
    dl->AddPolyline(pts, n, down ? inputLit(color) : color, ImDrawFlags_Closed, 2.5f);
}

static void drawInputDpad(ImDrawList* dl, ImVec2 c, u16 buttons) {
    const float w = 13.0f * kInputScale, r = 38.0f * kInputScale;
    const ImVec2 outline[12] = {
        ImVec2(-w, -r), ImVec2(w, -r), ImVec2(w, -w), ImVec2(r, -w), ImVec2(r, w), ImVec2(w, w),
        ImVec2(w, r), ImVec2(-w, r), ImVec2(-w, w), ImVec2(-r, w), ImVec2(-r, -w), ImVec2(-w, -w) };
    ImVec2 pts[12];
    for (int i = 0; i < 12; i++) pts[i] = ImVec2(c.x + outline[i].x, c.y + outline[i].y);

    struct Arm { ImVec2 a, b; u16 mask; } arms[4] = {
        { ImVec2(-w, -r), ImVec2(w, -w), PAD_BUTTON_UP },
        { ImVec2(-w, w),  ImVec2(w, r),  PAD_BUTTON_DOWN },
        { ImVec2(-r, -w), ImVec2(-w, w), PAD_BUTTON_LEFT },
        { ImVec2(w, -w),  ImVec2(r, w),  PAD_BUTTON_RIGHT } };
    for (const Arm& arm : arms) {
        if (buttons & arm.mask) dl->AddRectFilled(ImVec2(c.x + arm.a.x, c.y + arm.a.y), ImVec2(c.x + arm.b.x, c.y + arm.b.y), kInputColGrey);
    }
    dl->AddPolyline(pts, 12, kInputColGrey, ImDrawFlags_Closed, 2.5f);
}

static void drawInputControllerDiagram(bool recordPosition) {
    rainfall::InputSnapshot snap;
    rainfall::input::hooksGetSnapshot(&snap);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 origin = ImGui::GetCursorScreenPos();
    if (recordPosition) s_inputDiagramPos = origin;
    const ImVec2 size(512.0f * kInputScale + 4.0f, 342.0f * kInputScale);
    ImGui::Dummy(size);

    const float k = kInputScale;
    auto P = [&](float x, float y) { return ImVec2(origin.x + x * k, origin.y + (y + 40.0f) * k); };
    auto held = [&](u16 mask) { return (snap.buttons & mask) != 0; };

    const ImU32 zCol = IM_COL32(120, 92, 230, 255);
    drawInputBar(dl, P(40.0f, -34.0f), 150.0f * k, 12.0f, kInputColGrey, snap.triggerL / 255.0f);
    drawInputBar(dl, P(472.0f, -34.0f), -150.0f * k, 12.0f, kInputColGrey, snap.triggerR / 255.0f);
    drawInputBar(dl, P(380.0f, -8.0f), 90.0f * k, 9.0f, zCol, held(PAD_TRIGGER_Z) ? 1.0f : 0.0f);

    drawInputStickGate(dl, P(96.0f, 132.0f), 40.0f * k, 27.0f * k, snap.stickX, snap.stickY, kInputColGrey, true);
    drawInputStickGate(dl, P(338.0f, 250.0f), 40.0f * k, 27.0f * k, snap.substickX, snap.substickY, kInputColYellow, true);
    drawInputDpad(dl, P(172.0f, 252.0f), snap.buttons);

    drawInputRing(dl, P(258.0f, 133.0f), 14.0f * k, kInputColGrey, held(PAD_BUTTON_START));
    drawInputRing(dl, P(413.0f, 122.0f), 28.0f * k, kInputColGreen, held(PAD_BUTTON_A));
    drawInputRing(dl, P(352.0f, 162.0f), 17.0f * k, kInputColRed, held(PAD_BUTTON_B));

    ImVec2 ac = P(413.0f, 122.0f);
    drawInputArcButton(dl, ac, 63.0f * k, 13.0f * k, 222.0f, 266.0f, kInputColGrey, held(PAD_BUTTON_Y));
    drawInputArcButton(dl, ac, 61.0f * k, 13.0f * k, -21.0f, 23.0f, kInputColGrey, held(PAD_BUTTON_X));

    if (snap.turbo) dl->AddText(ImVec2(origin.x + 4.0f, origin.y + size.y - ImGui::GetTextLineHeight()), IM_COL32(255, 160, 60, 255), "TURBO");
}

static void drawGamepadSelector(int slot) {
    SDL_JoystickID currentID = rainfall::input::gamepadIdForSlot(slot);
    const char* preview = currentID ? rainfall::input::gamepadGetName(slot) : "not connected";

    if (ImGui::BeginCombo("##device", preview)) {
        int count = 0;
        SDL_JoystickID* devices = SDL_GetGamepads(&count);
        if (devices) {
            for (int j = 0; j < count; j++) {
                SDL_JoystickID id = devices[j];
                const char* name = SDL_GetGamepadNameForID(id);
                if (!name) name = "Unknown Controller";
                char label[256];
                snprintf(label, sizeof(label), "%s (ID %u)", name, (unsigned)id);

                bool selected = (id == currentID);
                if (ImGui::Selectable(label, selected)) {
                    rainfall::input::assignGamepadToSlot(id, slot);
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
            SDL_free(devices);
        }
        ImGui::EndCombo();
    }
}

static void drawInputDeviceList() {
    for (int i = 0; i < rainfall::input::kMaxGamepads; i++) {
        ImGui::PushID(i);
        bool connected = rainfall::input::gamepadIsConnected(i);
        ImGui::TextColored(connected ? ImVec4(0.45f, 0.9f, 0.55f, 1.0f) : ImVec4(0.55f, 0.55f, 0.58f, 1.0f),
                           "Pad %d", i);
        ImGui::SameLine();
        drawGamepadSelector(i);
        if (!connected) {
            ImGui::PopID();
            continue;
        }

        if (ImGui::TreeNode("##raw", "Raw input")) {
            for (int axis = 0; axis < 6; axis++) {
                float v = rainfall::input::gamepadAxisValue(i, axis);
                ImGui::ProgressBar(v * 0.5f + 0.5f, ImVec2(90.0f, 8.0f), "");
                ImGui::SameLine();
                ImGui::TextDisabled("axis %d  %+.2f", axis, v);
            }
            char buttons[rainfall::input::kGamepadButtonCount * 4 + 1] = {};
            int len = 0;
            for (int b = 0; b < rainfall::input::kGamepadButtonCount; b++) {
                if (rainfall::input::gamepadButtonHeld(i, b)) len += snprintf(buttons + len, sizeof(buttons) - len, "%d ", b);
            }
            ImGui::TextDisabled("buttons held: %s", len ? buttons : "none");
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
}

static void drawInputViewerPanel(const rainfall::dev::Panel& panel) {
    if (beginPanel(panel)) {
        ImGui::Checkbox("Pin", &s_pinInputViewer);
        ImGui::Separator();
        drawInputControllerDiagram(true);
        ImGui::Separator();
        drawInputDeviceList();
    }
    ImGui::End();
}

static void drawPinnedInputViewer() {
    if (s_visible || !s_showInputViewer || !s_pinInputViewer) return;

    ImGui::SetNextWindowBgAlpha(0.55f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                             ImGuiWindowFlags_NoInputs |
                             ImGuiWindowFlags_NoNav |
                             ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoBringToFrontOnFocus |
                             ImGuiWindowFlags_AlwaysAutoResize;
    ImVec2 pad = ImGui::GetStyle().WindowPadding;
    if (s_inputDiagramPos.x >= 0.0f) ImGui::SetNextWindowPos(ImVec2(s_inputDiagramPos.x - pad.x, s_inputDiagramPos.y - pad.y), ImGuiCond_Always);
    else ImGui::SetNextWindowPos(ImVec2(10.0f, 40.0f), ImGuiCond_FirstUseEver);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.22f, 0.22f, 0.24f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    if (ImGui::Begin("##input_viewer_pinned", nullptr, flags)) {
        drawInputControllerDiagram(false);
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

static void drawFPSCounter() {
    if (!s_showFPSCounter) return;

    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 10.0f, 10.0f), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.7f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                             ImGuiWindowFlags_NoInputs |
                             ImGuiWindowFlags_NoNav |
                             ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBringToFrontOnFocus |
                             ImGuiWindowFlags_AlwaysAutoResize;
    if (ImGui::Begin("##fps_counter", nullptr, flags)) {
        float fps = getFPS();
        ImVec4 col;
        if      (fps >= 55.0f) col = ImVec4(0.2f, 1.0f, 0.2f, 1.0f);
        else if (fps >= 30.0f) col = ImVec4(1.0f, 1.0f, 0.2f, 1.0f);
        else                   col = ImVec4(1.0f, 0.3f, 0.3f, 1.0f);

        ImGui::SetWindowFontScale(1.4f);
        ImGui::TextColored(col, "%.0f FPS", fps);
        ImGui::SetWindowFontScale(1.0f);

        if (s_fpsCounterDetailed && s_perfHistCount > 0) {
            int dispCount = s_perfHistCount < FPS_HISTORY_LEN ? s_perfHistCount : FPS_HISTORY_LEN;
            int offset    = (s_perfHistIdx - dispCount + FPS_HISTORY_LEN) % FPS_HISTORY_LEN;
            float lastLoop   = s_loopMsHistory[(s_perfHistIdx - 1 + FPS_HISTORY_LEN) % FPS_HISTORY_LEN];
            float lastRender = s_renderMsHistory[(s_perfHistIdx - 1 + FPS_HISTORY_LEN) % FPS_HISTORY_LEN];

            ImGui::Separator();

            ImGui::Text("Loop:        %.2f ms", lastLoop);
            ImGui::Text("Render:      %.2f ms", lastRender);
            ImGui::Text("Render wait: %.2f ms", s_lastRenderWaitMs.load(std::memory_order_relaxed));
            ImGui::Text("Delta:       %.4f", s_deltaTime);
            ImGui::Text("Draws:       %u -> %u", s_lastPreMerge.load(std::memory_order_relaxed),
                        s_lastDraws.load(std::memory_order_relaxed));

            ImGui::Spacing();

            char ov[32];
            snprintf(ov, sizeof(ov), "loop %.1fms", lastLoop);
            ImGui::PlotLines("##loop", s_loopMsHistory, dispCount, offset,
                             ov, 0.0f, 50.0f, ImVec2(200, 45));

            snprintf(ov, sizeof(ov), "render %.1fms", lastRender);
            ImGui::PlotLines("##render", s_renderMsHistory, dispCount, offset,
                             ov, 0.0f, 50.0f, ImVec2(200, 45));
        }
    }
    ImGui::End();
}
} // namespace rainfall::dev


#endif

void rainfall::dev::overlayRender(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, void* drawDataPtr) {
    if (!s_initialized.load(std::memory_order_acquire) || !cmd || !target) return;
    if (!drawDataPtr) return;

#ifdef RAINFALL_HAS_IMGUI
    ImDrawData* drawData = (ImDrawData*)drawDataPtr;
    if (drawData && drawData->TotalVtxCount > 0) {
        ImGui_ImplSDLGPU3_PrepareDrawData(drawData, cmd);

        SDL_GPUColorTargetInfo ct = {};
        ct.texture = target;
        ct.load_op = SDL_GPU_LOADOP_LOAD;
        ct.store_op = SDL_GPU_STOREOP_STORE;

        SDL_GPURenderPass* rp = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
        if (rp) {
            ImGui_ImplSDLGPU3_RenderDrawData(drawData, cmd, rp, nullptr);
            SDL_EndGPURenderPass(rp);
        }
    }
#else
    (void)cmd;
    (void)target;
    (void)drawDataPtr;
#endif
}

void rainfall::dev::overlayRenderGL(void* drawDataPtr) {
    if (!s_initialized.load(std::memory_order_acquire) || !drawDataPtr) return;

#if defined(RAINFALL_HAS_IMGUI) && HAS_OPENGL_BACKEND
    ImDrawData* drawData = (ImDrawData*)drawDataPtr;
    if (drawData && drawData->TotalVtxCount > 0) {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplOpenGL3_RenderDrawData(drawData);
    }
#else
    (void)drawDataPtr;
#endif
}

void rainfall::dev::overlaySetHostCallbacks(void (*overlayFn)(), void (*frameFn)(), void (*menuFn)()) {
    std::lock_guard<std::mutex> lock(s_hostCallbacksMutex);
    s_hostOverlayCallback = overlayFn;
    s_hostFrameCallback = frameFn;
    s_hostMenuCallback = menuFn;
}

void rainfall::dev::overlaySetIniPath(const char* path) {
#ifdef RAINFALL_HAS_IMGUI
    std::lock_guard<std::mutex> lock(s_iniPathMutex);
    s_hasCustomIniPath = true;
    s_iniPathDirty = true;
    if (path && path[0]) {
        snprintf(s_pendingIniPath, sizeof(s_pendingIniPath), "%s", path);
    } else {
        s_pendingIniPath[0] = '\0';
    }
#else
    (void)path;
#endif
}

bool rainfall::dev::overlayIsVisible() { return s_visible; }
void rainfall::dev::overlaySetVisible(bool visible) { s_visible = visible; }
void rainfall::dev::overlaySetFpsCounterVisible(bool visible) { s_showFPSCounter = visible; }

void rainfall::dev::overlayPushFrameSample(float loopMs) {
    s_loopMsHistory[s_perfHistIdx]  = loopMs;
    s_fpsHistory[s_perfHistIdx]     = getFPS();
    s_renderMsHistory[s_perfHistIdx] = s_lastRenderMs.load(std::memory_order_relaxed);
    s_perfHistIdx = (s_perfHistIdx + 1) % FPS_HISTORY_LEN;
    if (s_perfHistCount < FPS_HISTORY_LEN) s_perfHistCount++;
}

void rainfall::dev::overlaySetRenderStats(float renderMs, float renderWaitMs, u32 draws, u32 preMerge) {
    s_lastRenderMs.store(renderMs, std::memory_order_relaxed);
    s_lastRenderWaitMs.store(renderWaitMs, std::memory_order_relaxed);
    s_lastDraws.store(draws, std::memory_order_relaxed);
    s_lastPreMerge.store(preMerge, std::memory_order_relaxed);
}

bool rainfall::dev::overlayWantsInput() {
#ifdef RAINFALL_HAS_IMGUI
    if (!s_initialized.load(std::memory_order_acquire) || ImGui::GetCurrentContext() == nullptr) return false;
    if (!s_visible && !rainfall::dev::consoleIsOpen()) return false;
    return ImGui::GetIO().WantCaptureKeyboard || ImGui::GetIO().WantCaptureMouse;
#else
    return false;
#endif
}

bool rainfall::dev::overlayWantsTextInput() {
#ifdef RAINFALL_HAS_IMGUI
    if (!s_initialized.load(std::memory_order_acquire) || ImGui::GetCurrentContext() == nullptr) return false;
    if (!s_visible && !rainfall::dev::consoleIsOpen()) return false;
    return ImGui::GetIO().WantTextInput;
#else
    return false;
#endif
}

#endif
