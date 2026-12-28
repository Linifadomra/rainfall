#include "rainfall/dev/console.h"
#include "rainfall/dev/core.h"
#include "rainfall/dev/stats.h"
#include "rainfall/dev/capture.h"
#include "rainfall/dev/tweaker.h"
#include "rainfall/dev/validate.h"

#include "rainfall/platform/macros.h"

#if RAINFALL_DEV_MODE

#ifdef RAINFALL_HAS_IMGUI
#include "imgui.h"
#endif

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <cctype>
#include <cstring>
#include <mutex>
#include <vector>

namespace rainfall::dev {
struct ConsoleLine {
    char text[256];
    rainfall::dev::ConsoleOutputType type;
};

static std::atomic<bool> s_open{false};
static bool s_initialized = false;

static std::mutex s_consoleMutex;

static char s_inputBuf[rainfall::dev::kConsoleMaxInput] = {};
static char s_history[rainfall::dev::kConsoleMaxHistory][rainfall::dev::kConsoleMaxInput] = {};
static int s_historyCount = 0;
static int s_historyPos = -1;

static ConsoleLine s_output[rainfall::dev::kConsoleMaxOutput] = {};
static int s_outputCount = 0;
static int s_outputHead = 0;

static rainfall::ConsoleCommand s_commands[rainfall::dev::kConsoleMaxCommands] = {};
static int s_commandCount = 0;

static bool s_scrollToBottom = true;
static std::atomic<bool> s_focusInput{false};

static void addOutputLocked(rainfall::dev::ConsoleOutputType type, const char* text) {
    int idx = s_outputHead % rainfall::dev::kConsoleMaxOutput;
    strncpy(s_output[idx].text, text, 255);
    s_output[idx].text[255] = '\0';
    s_output[idx].type = type;
    s_outputHead++;
    if (s_outputCount < rainfall::dev::kConsoleMaxOutput) s_outputCount++;
    s_scrollToBottom = true;
}

static void addOutput(rainfall::dev::ConsoleOutputType type, const char* text) {
    std::lock_guard<std::mutex> lock(s_consoleMutex);
    addOutputLocked(type, text);
}

static void registerCommandLocked(const char* name, const char* help, rainfall::ConsoleCommandFn fn) {
    if (s_commandCount >= rainfall::dev::kConsoleMaxCommands) return;
    rainfall::ConsoleCommand* cmd = &s_commands[s_commandCount++];
    strncpy(cmd->name, name, 63); cmd->name[63] = '\0';
    strncpy(cmd->help, help ? help : "", 127); cmd->help[127] = '\0';
    cmd->fn = fn;
}

static void cmdHelp(int argc, const char** argv) {
    (void)argc; (void)argv;
    std::vector<rainfall::ConsoleCommand> snapshot;
    {
        std::lock_guard<std::mutex> lock(s_consoleMutex);
        int count = s_commandCount;
        if (count > rainfall::dev::kConsoleMaxCommands) count = rainfall::dev::kConsoleMaxCommands;
        snapshot.assign(s_commands, s_commands + count);
    }
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "=== Available Commands ===");
    for (const rainfall::ConsoleCommand& cmd : snapshot) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  %-20s %s", cmd.name, cmd.help);
    }
}

static void cmdClear(int argc, const char** argv) {
    (void)argc; (void)argv;
    std::lock_guard<std::mutex> lock(s_consoleMutex);
    s_outputCount = 0;
    s_outputHead = 0;
}

static void cmdStats(int argc, const char** argv) {
    (void)argc; (void)argv;
    const rainfall::dev::Stats* st = rainfall::dev::statsGet();
    if (!st) { rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Error, "Stats not available"); return; }
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "=== Frame Stats ===");
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  Frame: %u", st->frameNumber);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  Draw calls: %u", st->drawCalls);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  GPU cmds: %u (merged: %u)", st->gpuCommands, st->gpuCommandsMerged);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  Shader switches: %u", st->shaderSwitches);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  Texture switches: %u", st->textureSwitches);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  Vertex bytes: %u (%.1f%%)", st->vertexBytesUsed, st->ringBufferUsagePercent);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  Uniform bytes: %u (%.1f%%)", st->uniformBytesUsed, st->uniformBufferUsagePercent);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  Shaders compiled: %u", st->shadersCompiled);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  Validation: %u errors, %u warnings", st->validationErrors, st->validationWarnings);
}

static void cmdCapture(int argc, const char** argv) {
    (void)argc; (void)argv;
    rainfall::dev::captureTrigger();
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "Frame capture armed - will capture next frame");
}

static void cmdValidate(int argc, const char** argv) {
    if (argc < 2) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "Usage: validate <on|off>");
        return;
    }
    const rainfall::dev::Config* cfg = rainfall::dev::getConfig();
    if (!cfg) return;
    bool enable = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0 || strcmp(argv[1], "true") == 0);
    ((rainfall::dev::Config*)cfg)->enableValidation = enable;
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "Validation %s", enable ? "enabled" : "disabled");
}

static void cmdWireframe(int argc, const char** argv) {
    rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "wireframe is %s", ov->forceWireframe ? "ON" : "OFF");
        return;
    }
    ov->forceWireframe = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "Wireframe %s", ov->forceWireframe ? "ON" : "OFF");
}

static void cmdNoTextures(int argc, const char** argv) {
    rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "notex is %s", ov->forceNoTextures ? "ON" : "OFF");
        return;
    }
    ov->forceNoTextures = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "No-textures %s", ov->forceNoTextures ? "ON" : "OFF");
}

static void cmdNoBlend(int argc, const char** argv) {
    rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "noblend is %s", ov->forceNoBlend ? "ON" : "OFF");
        return;
    }
    ov->forceNoBlend = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "No-blend %s", ov->forceNoBlend ? "ON" : "OFF");
}

static void cmdNoCull(int argc, const char** argv) {
    rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "nocull is %s", ov->forceNoCull ? "ON" : "OFF");
        return;
    }
    ov->forceNoCull = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "No-cull %s", ov->forceNoCull ? "ON" : "OFF");
}

static void cmdNoDepth(int argc, const char** argv) {
    rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "nodepth is %s", ov->forceNoDepthTest ? "ON" : "OFF");
        return;
    }
    bool val = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    ov->forceNoDepthTest = val;
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "No-depth %s", val ? "ON" : "OFF");
}

static void cmdFreeze(int argc, const char** argv) {
    rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        ov->freezeFrame = !ov->freezeFrame;
    } else {
        ov->freezeFrame = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    }
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "Freeze frame %s", ov->freezeFrame ? "ON" : "OFF");
}

static void cmdTweakReset(int argc, const char** argv) {
    (void)argc; (void)argv;
    rainfall::dev::tweakerReset();
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "All tweaker overrides reset");
}

static void cmdLogLevel(int argc, const char** argv) {
    if (argc < 2) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "Usage: loglevel <debug|info|warn|error>");
        return;
    }
    if (strcmp(argv[1], "debug") == 0) rainfall::dev::setMinLogLevel(rainfall::LogLevel::Debug);
    else if (strcmp(argv[1], "info") == 0) rainfall::dev::setMinLogLevel(rainfall::LogLevel::Info);
    else if (strcmp(argv[1], "warn") == 0) rainfall::dev::setMinLogLevel(rainfall::LogLevel::Warn);
    else if (strcmp(argv[1], "error") == 0) rainfall::dev::setMinLogLevel(rainfall::LogLevel::Error);
    else { rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Error, "Unknown level: %s", argv[1]); return; }
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "Log level set to: %s", argv[1]);
}
} // namespace rainfall::dev


void rainfall::dev::consoleInit() {
    std::lock_guard<std::mutex> lock(s_consoleMutex);
    if (s_initialized) return;

    memset(s_inputBuf, 0, sizeof(s_inputBuf));
    s_historyCount = 0;
    s_historyPos = -1;
    s_outputCount = 0;
    s_outputHead = 0;
    s_scrollToBottom = true;
    s_commandCount = 0;
    s_open.store(false, std::memory_order_release);
    s_focusInput.store(false, std::memory_order_release);

    registerCommandLocked("help",        "List all commands",                    cmdHelp);
    registerCommandLocked("clear",       "Clear console output",                 cmdClear);
    registerCommandLocked("stats",       "Show frame statistics",                cmdStats);
    registerCommandLocked("capture",     "Capture next frame to file",           cmdCapture);
    registerCommandLocked("validate",    "Toggle validation (on/off)",           cmdValidate);
    registerCommandLocked("wireframe",   "Toggle wireframe (on/off)",            cmdWireframe);
    registerCommandLocked("notex",       "Toggle no-textures (on/off)",          cmdNoTextures);
    registerCommandLocked("noblend",     "Toggle no-blend (on/off)",             cmdNoBlend);
    registerCommandLocked("nocull",      "Toggle no-cull (on/off)",              cmdNoCull);
    registerCommandLocked("nodepth",     "Toggle no-depth (on/off)",             cmdNoDepth);
    registerCommandLocked("freeze",      "Toggle freeze frame",                  cmdFreeze);
    registerCommandLocked("tweak_reset", "Reset all tweaker overrides",          cmdTweakReset);
    registerCommandLocked("loglevel",    "Set log level (debug/info/warn/error)", cmdLogLevel);

    s_initialized = true;
    addOutputLocked(rainfall::dev::ConsoleOutputType::Info, "Rainfall Dev Console initialized. Type 'help' for commands.");
}

void rainfall::dev::consoleShutdown() {
    std::lock_guard<std::mutex> lock(s_consoleMutex);
    s_initialized = false;
}

void rainfall::dev::consoleToggle() {
    bool expected = s_open.load(std::memory_order_acquire);
    while (!s_open.compare_exchange_weak(expected, !expected, std::memory_order_acq_rel, std::memory_order_acquire)) {}
    if (!expected) s_focusInput.store(true, std::memory_order_release);
}

bool rainfall::dev::consoleIsOpen() { return s_open.load(std::memory_order_acquire); }

void rainfall::dev::consoleRegisterCommand(const char* name, const char* help, rainfall::ConsoleCommandFn fn) {
    if (!name || !name[0] || !fn) return;
    std::lock_guard<std::mutex> lock(s_consoleMutex);
    registerCommandLocked(name, help, fn);
}

void rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType type, const char* fmt, ...) {
    char buf[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    addOutput(type, buf);
}

void rainfall::dev::consoleExec(const char* cmdLine) {
    if (!cmdLine || !cmdLine[0]) return;

    char line[rainfall::dev::kConsoleMaxInput];
    strncpy(line, cmdLine, sizeof(line) - 1);
    line[sizeof(line) - 1] = '\0';

    char display[rainfall::dev::kConsoleMaxInput + 4];
    snprintf(display, sizeof(display), "> %s", line);

    {
        std::lock_guard<std::mutex> lock(s_consoleMutex);
        addOutputLocked(rainfall::dev::ConsoleOutputType::Cmd, display);
        if (s_historyCount < rainfall::dev::kConsoleMaxHistory) {
            strncpy(s_history[s_historyCount], line, rainfall::dev::kConsoleMaxInput - 1);
            s_history[s_historyCount][rainfall::dev::kConsoleMaxInput - 1] = '\0';
            s_historyCount++;
        } else {
            memmove(&s_history[0], &s_history[1], (rainfall::dev::kConsoleMaxHistory - 1) * rainfall::dev::kConsoleMaxInput);
            strncpy(s_history[rainfall::dev::kConsoleMaxHistory - 1], line, rainfall::dev::kConsoleMaxInput - 1);
            s_history[rainfall::dev::kConsoleMaxHistory - 1][rainfall::dev::kConsoleMaxInput - 1] = '\0';
        }
        s_historyPos = -1;
    }

    const char* argv[16] = {};
    int argc = 0;
    char* p = line;
    while (*p && argc < 16) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        argv[argc++] = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) *p++ = '\0';
    }
    if (argc == 0) return;

    rainfall::ConsoleCommandFn fn = nullptr;
    {
        std::lock_guard<std::mutex> lock(s_consoleMutex);
        for (int i = 0; i < s_commandCount; i++) {
            if (strcasecmp(s_commands[i].name, argv[0]) == 0) {
                fn = s_commands[i].fn;
                break;
            }
        }
    }
    if (fn) {
        fn(argc, argv);
        return;
    }

    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Error, "Unknown command: '%s'. Type 'help' for available commands.", argv[0]);
}

bool rainfall::dev::consoleWantsInput() {
    return s_open.load(std::memory_order_acquire);
}

#ifdef RAINFALL_HAS_IMGUI

namespace rainfall::dev {
static int inputCallback(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
        char entry[rainfall::dev::kConsoleMaxInput] = {};
        bool hasEntry = false;
        {
            std::lock_guard<std::mutex> lock(s_consoleMutex);
            if (s_historyCount == 0) return 0;

            if (data->EventKey == ImGuiKey_UpArrow) {
                if (s_historyPos == -1) s_historyPos = s_historyCount - 1;
                else if (s_historyPos > 0) s_historyPos--;
            } else if (data->EventKey == ImGuiKey_DownArrow) {
                if (s_historyPos != -1) {
                    s_historyPos++;
                    if (s_historyPos >= s_historyCount) s_historyPos = -1;
                }
            }

            if (s_historyPos >= 0) {
                strncpy(entry, s_history[s_historyPos], sizeof(entry) - 1);
                hasEntry = true;
            }
        }

        data->DeleteChars(0, data->BufTextLen);
        if (hasEntry) {
            data->InsertChars(0, entry);
        }
    }
    else if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
        const char* wordStart = data->Buf;
        const size_t prefixLen = data->BufTextLen > 0 ? (size_t)data->BufTextLen : 0;
        char matches[rainfall::dev::kConsoleMaxCommands][64];
        int matchCount = 0;
        {
            std::lock_guard<std::mutex> lock(s_consoleMutex);
            for (int i = 0; i < s_commandCount; i++) {
                if (strncasecmp(s_commands[i].name, wordStart, prefixLen) == 0) {
                    strncpy(matches[matchCount], s_commands[i].name, 63);
                    matches[matchCount][63] = '\0';
                    matchCount++;
                }
            }
        }
        if (matchCount == 1) {
            data->DeleteChars(0, data->BufTextLen);
            data->InsertChars(0, matches[0]);
            data->InsertChars(data->BufTextLen, " ");
        } else if (matchCount > 1) {
            rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "Matches:");
            for (int i = 0; i < matchCount; i++) {
                rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  %s", matches[i]);
            }
        }
    }
    return 0;
}
} // namespace rainfall::dev


void rainfall::dev::consoleDrawImGui() {
    if (!s_open.load(std::memory_order_acquire)) return;

    ImGuiIO& io = ImGui::GetIO();
    float consoleHeight = io.DisplaySize.y * 0.4f;

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, consoleHeight));
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.05f, 0.05f, 0.08f, 0.92f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.3f, 0.5f, 0.8f, 0.5f));

    if (ImGui::Begin("##DevConsole", nullptr, flags)) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 2));

        float footerHeight = ImGui::GetStyle().ItemSpacing.y + ImGui::GetFrameHeightWithSpacing();
        ImGui::BeginChild("ConsoleOutput", ImVec2(0, -footerHeight), false,
                          ImGuiWindowFlags_HorizontalScrollbar);

        std::vector<ConsoleLine> drawSnapshot;
        bool scrollToBottom = false;
        {
            std::lock_guard<std::mutex> lock(s_consoleMutex);
            const u32 count = (u32)s_outputCount;
            drawSnapshot.reserve(count);
            u32 start = (s_outputCount < rainfall::dev::kConsoleMaxOutput) ? 0 : (u32)(s_outputHead % rainfall::dev::kConsoleMaxOutput);
            for (u32 i = 0; i < count; i++) {
                u32 idx = (start + i) % rainfall::dev::kConsoleMaxOutput;
                drawSnapshot.push_back(s_output[idx]);
            }
            scrollToBottom = s_scrollToBottom;
            s_scrollToBottom = false;
        }

        for (const ConsoleLine& line : drawSnapshot) {
            ImVec4 color;
            switch (line.type) {
                case rainfall::dev::ConsoleOutputType::Info:    color = ImVec4(0.4f, 0.7f, 1.0f, 1.0f); break;
                case rainfall::dev::ConsoleOutputType::Warn:    color = ImVec4(1.0f, 0.9f, 0.3f, 1.0f); break;
                case rainfall::dev::ConsoleOutputType::Error:   color = ImVec4(1.0f, 0.3f, 0.3f, 1.0f); break;
                case rainfall::dev::ConsoleOutputType::Success: color = ImVec4(0.3f, 1.0f, 0.3f, 1.0f); break;
                case rainfall::dev::ConsoleOutputType::Cmd:     color = ImVec4(0.8f, 0.8f, 0.4f, 1.0f); break;
                default:             color = ImVec4(0.85f, 0.85f, 0.85f, 1.0f); break;
            }
            ImGui::TextColored(color, "%s", line.text);
        }

        if (scrollToBottom) {
            ImGui::SetScrollHereY(1.0f);
        }

        ImGui::EndChild();

        ImGui::Separator();

        ImGuiInputTextFlags inputFlags = ImGuiInputTextFlags_EnterReturnsTrue |
                                          ImGuiInputTextFlags_CallbackCompletion |
                                          ImGuiInputTextFlags_CallbackHistory;

        if (s_focusInput.exchange(false, std::memory_order_acq_rel)) {
            ImGui::SetKeyboardFocusHere();
        }

        ImGui::PushItemWidth(-1);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.1f, 0.1f, 0.15f, 1.0f));
        if (ImGui::InputText("##ConsoleInput", s_inputBuf, rainfall::dev::kConsoleMaxInput, inputFlags, inputCallback)) {
            if (s_inputBuf[0]) {
                rainfall::dev::consoleExec(s_inputBuf);
                s_inputBuf[0] = '\0';
            }
            s_focusInput.store(true, std::memory_order_release);
        }
        ImGui::PopStyleColor();
        ImGui::PopItemWidth();

        ImGui::PopStyleVar();
    }
    ImGui::End();

    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
}
#endif

#endif
