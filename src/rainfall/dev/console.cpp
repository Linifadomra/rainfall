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

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <ctype.h>

typedef struct {
    char text[256];
    RFConsoleOutputType type;
} ConsoleLine;

static bool s_open = false;
static bool s_initialized = false;

static char s_inputBuf[RF_CONSOLE_MAX_INPUT] = {};
static char s_history[RF_CONSOLE_MAX_HISTORY][RF_CONSOLE_MAX_INPUT] = {};
static int s_historyCount = 0;
static int s_historyPos = -1;

static ConsoleLine s_output[RF_CONSOLE_MAX_OUTPUT] = {};
static int s_outputCount = 0;
static int s_outputHead = 0;

static RFConsoleCommand s_commands[RF_CONSOLE_MAX_COMMANDS] = {};
static int s_commandCount = 0;

static bool s_scrollToBottom = true;
static bool s_focusInput = false;

static void addOutput(RFConsoleOutputType type, const char* text) {
    int idx = s_outputHead % RF_CONSOLE_MAX_OUTPUT;
    strncpy(s_output[idx].text, text, 255);
    s_output[idx].text[255] = '\0';
    s_output[idx].type = type;
    s_outputHead++;
    if (s_outputCount < RF_CONSOLE_MAX_OUTPUT) s_outputCount++;
    s_scrollToBottom = true;
}

static void cmdHelp(int argc, const char** argv) {
    (void)argc; (void)argv;
    rfDevConsolePrint(RF_CON_INFO, "=== Available Commands ===");
    for (int i = 0; i < s_commandCount; i++) {
        rfDevConsolePrint(RF_CON_TEXT, "  %-20s %s", s_commands[i].name, s_commands[i].help);
    }
}

static void cmdClear(int argc, const char** argv) {
    (void)argc; (void)argv;
    s_outputCount = 0;
    s_outputHead = 0;
}

static void cmdStats(int argc, const char** argv) {
    (void)argc; (void)argv;
    const RFDevStats* st = rfDevStatsGet();
    if (!st) { rfDevConsolePrint(RF_CON_ERROR, "Stats not available"); return; }
    rfDevConsolePrint(RF_CON_INFO, "=== Frame Stats ===");
    rfDevConsolePrint(RF_CON_TEXT, "  Frame: %u", st->frameNumber);
    rfDevConsolePrint(RF_CON_TEXT, "  Draw calls: %u", st->drawCalls);
    rfDevConsolePrint(RF_CON_TEXT, "  GPU cmds: %u (merged: %u)", st->gpuCommands, st->gpuCommandsMerged);
    rfDevConsolePrint(RF_CON_TEXT, "  Shader switches: %u", st->shaderSwitches);
    rfDevConsolePrint(RF_CON_TEXT, "  Texture switches: %u", st->textureSwitches);
    rfDevConsolePrint(RF_CON_TEXT, "  Vertex bytes: %u (%.1f%%)", st->vertexBytesUsed, st->ringBufferUsagePercent);
    rfDevConsolePrint(RF_CON_TEXT, "  Uniform bytes: %u (%.1f%%)", st->uniformBytesUsed, st->uniformBufferUsagePercent);
    rfDevConsolePrint(RF_CON_TEXT, "  Shaders compiled: %u", st->shadersCompiled);
    rfDevConsolePrint(RF_CON_TEXT, "  Validation: %u errors, %u warnings", st->validationErrors, st->validationWarnings);
}

static void cmdCapture(int argc, const char** argv) {
    (void)argc; (void)argv;
    rf_dev_capture_trigger();
    rfDevConsolePrint(RF_CON_SUCCESS, "Frame capture armed - will capture next frame");
}

static void cmdValidate(int argc, const char** argv) {
    if (argc < 2) {
        rfDevConsolePrint(RF_CON_INFO, "Usage: validate <on|off>");
        return;
    }
    const RFDevConfig* cfg = rfDevGetConfig();
    if (!cfg) return;
    bool enable = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0 || strcmp(argv[1], "true") == 0);
    ((RFDevConfig*)cfg)->enableValidation = enable;
    rfDevConsolePrint(RF_CON_SUCCESS, "Validation %s", enable ? "enabled" : "disabled");
}

static void cmdWireframe(int argc, const char** argv) {
    RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rfDevConsolePrint(RF_CON_INFO, "wireframe is %s", ov->forceWireframe ? "ON" : "OFF");
        return;
    }
    ov->forceWireframe = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rfDevConsolePrint(RF_CON_SUCCESS, "Wireframe %s", ov->forceWireframe ? "ON" : "OFF");
}

static void cmdNoTextures(int argc, const char** argv) {
    RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rfDevConsolePrint(RF_CON_INFO, "notex is %s", ov->forceNoTextures ? "ON" : "OFF");
        return;
    }
    ov->forceNoTextures = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rfDevConsolePrint(RF_CON_SUCCESS, "No-textures %s", ov->forceNoTextures ? "ON" : "OFF");
}

static void cmdNoBlend(int argc, const char** argv) {
    RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rfDevConsolePrint(RF_CON_INFO, "noblend is %s", ov->forceNoBlend ? "ON" : "OFF");
        return;
    }
    ov->forceNoBlend = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rfDevConsolePrint(RF_CON_SUCCESS, "No-blend %s", ov->forceNoBlend ? "ON" : "OFF");
}

static void cmdNoCull(int argc, const char** argv) {
    RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rfDevConsolePrint(RF_CON_INFO, "nocull is %s", ov->forceNoCull ? "ON" : "OFF");
        return;
    }
    ov->forceNoCull = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rfDevConsolePrint(RF_CON_SUCCESS, "No-cull %s", ov->forceNoCull ? "ON" : "OFF");
}

static void cmdNoDepth(int argc, const char** argv) {
    RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rfDevConsolePrint(RF_CON_INFO, "nodepth: test=%s write=%s",
                          ov->forceNoDepthTest ? "OFF" : "on",
                          ov->forceNoDepthWrite ? "OFF" : "on");
        return;
    }
    bool val = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    ov->forceNoDepthTest = val;
    ov->forceNoDepthWrite = val;
    rfDevConsolePrint(RF_CON_SUCCESS, "No-depth %s", val ? "ON (test+write disabled)" : "OFF");
}

static void cmdNoFog(int argc, const char** argv) {
    RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rfDevConsolePrint(RF_CON_INFO, "nofog is %s", ov->forceNoFog ? "ON" : "OFF");
        return;
    }
    ov->forceNoFog = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rfDevConsolePrint(RF_CON_SUCCESS, "No-fog %s", ov->forceNoFog ? "ON" : "OFF");
}

static void cmdNoLighting(int argc, const char** argv) {
    RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rfDevConsolePrint(RF_CON_INFO, "nolight is %s", ov->forceNoLighting ? "ON" : "OFF");
        return;
    }
    ov->forceNoLighting = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    rfDevConsolePrint(RF_CON_SUCCESS, "No-lighting %s", ov->forceNoLighting ? "ON" : "OFF");
}

static void cmdFreeze(int argc, const char** argv) {
    RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        ov->freezeFrame = !ov->freezeFrame;
    } else {
        ov->freezeFrame = (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "1") == 0);
    }
    rfDevConsolePrint(RF_CON_SUCCESS, "Freeze frame %s", ov->freezeFrame ? "ON" : "OFF");
}

static void cmdTweakReset(int argc, const char** argv) {
    (void)argc; (void)argv;
    rfDevTweakerReset();
    rfDevConsolePrint(RF_CON_SUCCESS, "All tweaker overrides reset");
}

static void cmdIsolateTev(int argc, const char** argv) {
    RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rfDevConsolePrint(RF_CON_INFO, "isolate_tev = %d (-1 = off)", ov->isolateTevStage);
        return;
    }
    ov->isolateTevStage = atoi(argv[1]);
    if (ov->isolateTevStage < -1) ov->isolateTevStage = -1;
    if (ov->isolateTevStage > 15) ov->isolateTevStage = 15;
    rfDevConsolePrint(RF_CON_SUCCESS, "Isolate TEV stage: %d", ov->isolateTevStage);
}

static void cmdFilterShader(int argc, const char** argv) {
    RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
    if (!ov) return;
    if (argc < 2) {
        rfDevConsolePrint(RF_CON_INFO, "filter_shader = 0x%016llX (%s)",
                          (unsigned long long)ov->filterShaderHash,
                          ov->filterShaderHash ? "active" : "off");
        return;
    }
    if (strcmp(argv[1], "off") == 0 || strcmp(argv[1], "0") == 0) {
        ov->filterShaderHash = 0;
        rfDevConsolePrint(RF_CON_SUCCESS, "Shader filter cleared");
    } else {
        ov->filterShaderHash = strtoull(argv[1], NULL, 0);
        ov->invertShaderFilter = (argc > 2 && strcmp(argv[2], "invert") == 0);
        rfDevConsolePrint(RF_CON_SUCCESS, "Filtering shader 0x%016llX%s",
                          (unsigned long long)ov->filterShaderHash,
                          ov->invertShaderFilter ? " (inverted)" : "");
    }
}

static void cmdLogLevel(int argc, const char** argv) {
    if (argc < 2) {
        rfDevConsolePrint(RF_CON_INFO, "Usage: loglevel <debug|info|warn|error>");
        return;
    }
    if (strcmp(argv[1], "debug") == 0) rfDevSetMinLogLevel(RF_LOG_DEBUG);
    else if (strcmp(argv[1], "info") == 0) rfDevSetMinLogLevel(RF_LOG_INFO);
    else if (strcmp(argv[1], "warn") == 0) rfDevSetMinLogLevel(RF_LOG_WARN);
    else if (strcmp(argv[1], "error") == 0) rfDevSetMinLogLevel(RF_LOG_ERROR);
    else { rfDevConsolePrint(RF_CON_ERROR, "Unknown level: %s", argv[1]); return; }
    rfDevConsolePrint(RF_CON_SUCCESS, "Log level set to: %s", argv[1]);
}

void rfDevConsoleInit(void) {
    if (s_initialized) return;

    memset(s_inputBuf, 0, sizeof(s_inputBuf));
    s_historyCount = 0;
    s_historyPos = -1;
    s_outputCount = 0;
    s_outputHead = 0;
    s_commandCount = 0;
    s_open = false;

    rfDevConsoleRegisterCommand("help",          "List all commands",                cmdHelp);
    rfDevConsoleRegisterCommand("clear",         "Clear console output",             cmdClear);
    rfDevConsoleRegisterCommand("stats",         "Show frame statistics",            cmdStats);
    rfDevConsoleRegisterCommand("capture",       "Capture next frame to file",       cmdCapture);
    rfDevConsoleRegisterCommand("validate",      "Toggle validation (on/off)",       cmdValidate);
    rfDevConsoleRegisterCommand("wireframe",     "Toggle wireframe (on/off)",        cmdWireframe);
    rfDevConsoleRegisterCommand("notex",         "Toggle no-textures (on/off)",      cmdNoTextures);
    rfDevConsoleRegisterCommand("noblend",       "Toggle no-blend (on/off)",         cmdNoBlend);
    rfDevConsoleRegisterCommand("nocull",        "Toggle no-cull (on/off)",          cmdNoCull);
    rfDevConsoleRegisterCommand("nodepth",       "Toggle no-depth (on/off)",         cmdNoDepth);
    rfDevConsoleRegisterCommand("nofog",         "Toggle no-fog (on/off)",           cmdNoFog);
    rfDevConsoleRegisterCommand("nolight",       "Toggle no-lighting (on/off)",      cmdNoLighting);
    rfDevConsoleRegisterCommand("freeze",        "Toggle freeze frame",              cmdFreeze);
    rfDevConsoleRegisterCommand("tweak_reset",   "Reset all tweaker overrides",      cmdTweakReset);
    rfDevConsoleRegisterCommand("isolate_tev",   "Isolate TEV stage (-1=off, 0-15)", cmdIsolateTev);
    rfDevConsoleRegisterCommand("filter_shader", "Filter by shader hash (hex/off)",  cmdFilterShader);
    rfDevConsoleRegisterCommand("loglevel",      "Set log level (debug/info/warn/error)", cmdLogLevel);

    s_initialized = true;
    addOutput(RF_CON_INFO, "Rainfall Dev Console initialized. Type 'help' for commands.");
}

void rfDevConsoleShutdown(void) {
    s_initialized = false;
}

void rfDevConsoleToggle(void) {
    s_open = !s_open;
    if (s_open) s_focusInput = true;
}

bool rfDevConsoleIsOpen(void) { return s_open; }

void rfDevConsoleRegisterCommand(const char* name, const char* help, RFConsoleCommandFn fn) {
    if (s_commandCount >= RF_CONSOLE_MAX_COMMANDS) return;
    RFConsoleCommand* cmd = &s_commands[s_commandCount++];
    strncpy(cmd->name, name, 63); cmd->name[63] = '\0';
    strncpy(cmd->help, help, 127); cmd->help[127] = '\0';
    cmd->fn = fn;
}

void rfDevConsolePrint(RFConsoleOutputType type, const char* fmt, ...) {
    char buf[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    addOutput(type, buf);
}

void rfDevConsoleExec(const char* cmdLine) {
    if (!cmdLine || !cmdLine[0]) return;

    char line[RF_CONSOLE_MAX_INPUT];
    strncpy(line, cmdLine, sizeof(line) - 1);
    line[sizeof(line) - 1] = '\0';

    char display[RF_CONSOLE_MAX_INPUT + 4];
    snprintf(display, sizeof(display), "> %s", line);
    addOutput(RF_CON_CMD, display);

    if (s_historyCount < RF_CONSOLE_MAX_HISTORY) {
        strncpy(s_history[s_historyCount], line, RF_CONSOLE_MAX_INPUT - 1);
        s_historyCount++;
    } else {
        memmove(&s_history[0], &s_history[1], (RF_CONSOLE_MAX_HISTORY - 1) * RF_CONSOLE_MAX_INPUT);
        strncpy(s_history[RF_CONSOLE_MAX_HISTORY - 1], line, RF_CONSOLE_MAX_INPUT - 1);
    }
    s_historyPos = -1;

    const char* argv[16] = {};
    int argc = 0;
    char* tok = strtok(line, " \t");
    while (tok && argc < 16) {
        argv[argc++] = tok;
        tok = strtok(NULL, " \t");
    }
    if (argc == 0) return;

    for (int i = 0; i < s_commandCount; i++) {
        if (strcasecmp(s_commands[i].name, argv[0]) == 0) {
            s_commands[i].fn(argc, argv);
            return;
        }
    }

    rfDevConsolePrint(RF_CON_ERROR, "Unknown command: '%s'. Type 'help' for available commands.", argv[0]);
}

bool rfDevConsoleWantsInput(void) {
    return s_open;
}

#ifdef RAINFALL_HAS_IMGUI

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
            rfDevConsolePrint(RF_CON_TEXT, "Matches:");
            for (int i = 0; i < s_commandCount; i++) {
                if (strncasecmp(s_commands[i].name, wordStart, data->BufTextLen) == 0) {
                    rfDevConsolePrint(RF_CON_TEXT, "  %s", s_commands[i].name);
                }
            }
        }
    }
    return 0;
}

void rfDevConsoleDrawImGui(void) {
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

        u32 start = (s_outputCount < RF_CONSOLE_MAX_OUTPUT) ? 0 : (s_outputHead % RF_CONSOLE_MAX_OUTPUT);
        for (u32 i = 0; i < (u32)s_outputCount; i++) {
            u32 idx = (start + i) % RF_CONSOLE_MAX_OUTPUT;
            const ConsoleLine* line = &s_output[idx];
            ImVec4 color;
            switch (line->type) {
                case RF_CON_INFO:    color = ImVec4(0.4f, 0.7f, 1.0f, 1.0f); break;
                case RF_CON_WARN:    color = ImVec4(1.0f, 0.9f, 0.3f, 1.0f); break;
                case RF_CON_ERROR:   color = ImVec4(1.0f, 0.3f, 0.3f, 1.0f); break;
                case RF_CON_SUCCESS: color = ImVec4(0.3f, 1.0f, 0.3f, 1.0f); break;
                case RF_CON_CMD:     color = ImVec4(0.8f, 0.8f, 0.4f, 1.0f); break;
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
        if (ImGui::InputText("##ConsoleInput", s_inputBuf, RF_CONSOLE_MAX_INPUT, inputFlags, inputCallback)) {
            if (s_inputBuf[0]) {
                rfDevConsoleExec(s_inputBuf);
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
