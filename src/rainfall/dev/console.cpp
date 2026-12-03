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

#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <cctype>

namespace rainfall::dev {
struct ConsoleLine {
    char text[256];
    rainfall::dev::ConsoleOutputType type;
};

static bool s_open = false;
static bool s_initialized = false;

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
static bool s_focusInput = false;

static void addOutput(rainfall::dev::ConsoleOutputType type, const char* text) {
    int idx = s_outputHead % rainfall::dev::kConsoleMaxOutput;
    strncpy(s_output[idx].text, text, 255);
    s_output[idx].text[255] = '\0';
    s_output[idx].type = type;
    s_outputHead++;
    if (s_outputCount < rainfall::dev::kConsoleMaxOutput) s_outputCount++;
    s_scrollToBottom = true;
}

static void cmdHelp(int argc, const char** argv) {
    (void)argc; (void)argv;
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "=== Available Commands ===");
    for (int i = 0; i < s_commandCount; i++) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  %-20s %s", s_commands[i].name, s_commands[i].help);
    }
}

static void cmdClear(int argc, const char** argv) {
    (void)argc; (void)argv;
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
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "nodepth: test=%s write=%s",
                          ov->forceNoDepthTest ? "OFF" : "on",
                          ov->forceNoDepthWrite ? "OFF" : "on");
        return;
    }
    bool val = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    ov->forceNoDepthTest = val;
    ov->forceNoDepthWrite = val;
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "No-depth %s", val ? "ON (test+write disabled)" : "OFF");
}

static void cmdNoFog(int argc, const char** argv) {
    rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "nofog is %s", ov->forceNoFog ? "ON" : "OFF");
        return;
    }
    ov->forceNoFog = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "No-fog %s", ov->forceNoFog ? "ON" : "OFF");
}

static void cmdNoLighting(int argc, const char** argv) {
    rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "nolight is %s", ov->forceNoLighting ? "ON" : "OFF");
        return;
    }
    ov->forceNoLighting = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "No-lighting %s", ov->forceNoLighting ? "ON" : "OFF");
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

static void cmdIsolateTev(int argc, const char** argv) {
    rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "isolate_tev = %d (-1 = off)", ov->isolateTevStage);
        return;
    }
    ov->isolateTevStage = atoi(argv[1]);
    if (ov->isolateTevStage < -1) ov->isolateTevStage = -1;
    if (ov->isolateTevStage > 15) ov->isolateTevStage = 15;
    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "Isolate TEV stage: %d", ov->isolateTevStage);
}

static void cmdFilterShader(int argc, const char** argv) {
    rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Info, "filter_shader = 0x%016llX (%s)",
                          (unsigned long long)ov->filterShaderHash,
                          ov->filterShaderHash ? "active" : "off");
        return;
    }
    if (strcmp(argv[1], "off") == 0 || strcmp(argv[1], "0") == 0) {
        ov->filterShaderHash = 0;
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "Shader filter cleared");
    } else {
        ov->filterShaderHash = strtoull(argv[1], nullptr, 0);
        ov->invertShaderFilter = (argc > 2 && strcmp(argv[2], "invert") == 0);
        rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Success, "Filtering shader 0x%016llX%s",
                          (unsigned long long)ov->filterShaderHash,
                          ov->invertShaderFilter ? " (inverted)" : "");
    }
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
    if (s_initialized) return;

    memset(s_inputBuf, 0, sizeof(s_inputBuf));
    s_historyCount = 0;
    s_historyPos = -1;
    s_outputCount = 0;
    s_outputHead = 0;
    s_commandCount = 0;
    s_open = false;

    rainfall::dev::consoleRegisterCommand("help",          "List all commands",                cmdHelp);
    rainfall::dev::consoleRegisterCommand("clear",         "Clear console output",             cmdClear);
    rainfall::dev::consoleRegisterCommand("stats",         "Show frame statistics",            cmdStats);
    rainfall::dev::consoleRegisterCommand("capture",       "Capture next frame to file",       cmdCapture);
    rainfall::dev::consoleRegisterCommand("validate",      "Toggle validation (on/off)",       cmdValidate);
    rainfall::dev::consoleRegisterCommand("wireframe",     "Toggle wireframe (on/off)",        cmdWireframe);
    rainfall::dev::consoleRegisterCommand("notex",         "Toggle no-textures (on/off)",      cmdNoTextures);
    rainfall::dev::consoleRegisterCommand("noblend",       "Toggle no-blend (on/off)",         cmdNoBlend);
    rainfall::dev::consoleRegisterCommand("nocull",        "Toggle no-cull (on/off)",          cmdNoCull);
    rainfall::dev::consoleRegisterCommand("nodepth",       "Toggle no-depth (on/off)",         cmdNoDepth);
    rainfall::dev::consoleRegisterCommand("nofog",         "Toggle no-fog (on/off)",           cmdNoFog);
    rainfall::dev::consoleRegisterCommand("nolight",       "Toggle no-lighting (on/off)",      cmdNoLighting);
    rainfall::dev::consoleRegisterCommand("freeze",        "Toggle freeze frame",              cmdFreeze);
    rainfall::dev::consoleRegisterCommand("tweak_reset",   "Reset all tweaker overrides",      cmdTweakReset);
    rainfall::dev::consoleRegisterCommand("isolate_tev",   "Isolate TEV stage (-1=off, 0-15)", cmdIsolateTev);
    rainfall::dev::consoleRegisterCommand("filter_shader", "Filter by shader hash (hex/off)",  cmdFilterShader);
    rainfall::dev::consoleRegisterCommand("loglevel",      "Set log level (debug/info/warn/error)", cmdLogLevel);

    s_initialized = true;
    addOutput(rainfall::dev::ConsoleOutputType::Info, "Rainfall Dev Console initialized. Type 'help' for commands.");
}

void rainfall::dev::consoleShutdown() {
    s_initialized = false;
}

void rainfall::dev::consoleToggle() {
    s_open = !s_open;
    if (s_open) s_focusInput = true;
}

bool rainfall::dev::consoleIsOpen() { return s_open; }

void rainfall::dev::consoleRegisterCommand(const char* name, const char* help, rainfall::ConsoleCommandFn fn) {
    if (s_commandCount >= rainfall::dev::kConsoleMaxCommands) return;
    rainfall::ConsoleCommand* cmd = &s_commands[s_commandCount++];
    strncpy(cmd->name, name, 63); cmd->name[63] = '\0';
    strncpy(cmd->help, help, 127); cmd->help[127] = '\0';
    cmd->fn = fn;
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
    addOutput(rainfall::dev::ConsoleOutputType::Cmd, display);

    if (s_historyCount < rainfall::dev::kConsoleMaxHistory) {
        strncpy(s_history[s_historyCount], line, rainfall::dev::kConsoleMaxInput - 1);
        s_historyCount++;
    } else {
        memmove(&s_history[0], &s_history[1], (rainfall::dev::kConsoleMaxHistory - 1) * rainfall::dev::kConsoleMaxInput);
        strncpy(s_history[rainfall::dev::kConsoleMaxHistory - 1], line, rainfall::dev::kConsoleMaxInput - 1);
    }
    s_historyPos = -1;

    const char* argv[16] = {};
    int argc = 0;
    char* tok = strtok(line, " \t");
    while (tok && argc < 16) {
        argv[argc++] = tok;
        tok = strtok(nullptr, " \t");
    }
    if (argc == 0) return;

    for (int i = 0; i < s_commandCount; i++) {
        if (strcasecmp(s_commands[i].name, argv[0]) == 0) {
            s_commands[i].fn(argc, argv);
            return;
        }
    }

    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Error, "Unknown command: '%s'. Type 'help' for available commands.", argv[0]);
}

bool rainfall::dev::consoleWantsInput() {
    return s_open;
}

#ifdef RAINFALL_HAS_IMGUI

namespace rainfall::dev {
static int inputCallback(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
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
            data->DeleteChars(0, data->BufTextLen);
            data->InsertChars(0, s_history[s_historyPos]);
        } else {
            data->DeleteChars(0, data->BufTextLen);
        }
    }
    else if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
        const char* wordStart = data->Buf;
        int matchCount = 0;
        int lastMatch = -1;
        for (int i = 0; i < s_commandCount; i++) {
            if (strncasecmp(s_commands[i].name, wordStart, data->BufTextLen) == 0) {
                matchCount++;
                lastMatch = i;
            }
        }
        if (matchCount == 1) {
            data->DeleteChars(0, data->BufTextLen);
            data->InsertChars(0, s_commands[lastMatch].name);
            data->InsertChars(data->BufTextLen, " ");
        } else if (matchCount > 1) {
            rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "Matches:");
            for (int i = 0; i < s_commandCount; i++) {
                if (strncasecmp(s_commands[i].name, wordStart, data->BufTextLen) == 0) {
                    rainfall::dev::consolePrint(rainfall::dev::ConsoleOutputType::Text, "  %s", s_commands[i].name);
                }
            }
        }
    }
    return 0;
}
} // namespace rainfall::dev


void rainfall::dev::consoleDrawImGui() {
    if (!s_open) return;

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

        u32 start = (s_outputCount < rainfall::dev::kConsoleMaxOutput) ? 0 : (s_outputHead % rainfall::dev::kConsoleMaxOutput);
        for (u32 i = 0; i < (u32)s_outputCount; i++) {
            u32 idx = (start + i) % rainfall::dev::kConsoleMaxOutput;
            const ConsoleLine* line = &s_output[idx];
            ImVec4 color;
            switch (line->type) {
                case rainfall::dev::ConsoleOutputType::Info:    color = ImVec4(0.4f, 0.7f, 1.0f, 1.0f); break;
                case rainfall::dev::ConsoleOutputType::Warn:    color = ImVec4(1.0f, 0.9f, 0.3f, 1.0f); break;
                case rainfall::dev::ConsoleOutputType::Error:   color = ImVec4(1.0f, 0.3f, 0.3f, 1.0f); break;
                case rainfall::dev::ConsoleOutputType::Success: color = ImVec4(0.3f, 1.0f, 0.3f, 1.0f); break;
                case rainfall::dev::ConsoleOutputType::Cmd:     color = ImVec4(0.8f, 0.8f, 0.4f, 1.0f); break;
                default:             color = ImVec4(0.85f, 0.85f, 0.85f, 1.0f); break;
            }
            ImGui::TextColored(color, "%s", line->text);
        }

        if (s_scrollToBottom) {
            ImGui::SetScrollHereY(1.0f);
            s_scrollToBottom = false;
        }

        ImGui::EndChild();

        ImGui::Separator();

        ImGuiInputTextFlags inputFlags = ImGuiInputTextFlags_EnterReturnsTrue |
                                          ImGuiInputTextFlags_CallbackCompletion |
                                          ImGuiInputTextFlags_CallbackHistory;

        if (s_focusInput) {
            ImGui::SetKeyboardFocusHere();
            s_focusInput = false;
        }

        ImGui::PushItemWidth(-1);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.1f, 0.1f, 0.15f, 1.0f));
        if (ImGui::InputText("##ConsoleInput", s_inputBuf, rainfall::dev::kConsoleMaxInput, inputFlags, inputCallback)) {
            if (s_inputBuf[0]) {
                rainfall::dev::consoleExec(s_inputBuf);
                s_inputBuf[0] = '\0';
            }
            s_focusInput = true;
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
