#include <gxt/run.h>

#include "rainfall/log.h"
#include "rainfall/dev/snapshot.h"
#include "rainfall/render/rf/renderer.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

constexpr int kTolerance = 2;

static const char* s_exportDir = std::getenv("GXT_EXPORT");
static bool s_replay = s_exportDir || std::getenv("GXT_REPLAY");

struct Shot {
    std::atomic<bool> done{false};
    std::vector<unsigned char> rgba;
    int width = 0;
    int height = 0;
};

struct Diff {
    int bad = 0;
    int edge = 0;
    int interior = 0;
    int maxError = 0;
    int minX = 1 << 30, minY = 1 << 30, maxX = -1, maxY = -1;
};

struct Result {
    bool ran = false;
    bool ok = false;
    std::string problem;
    Diff diff;
    std::string diffImage;
#if RAINFALL_DEV_MODE
    rainfall::dev::FrameReplayResult replay;
#endif
};

struct SceneResult {
    std::string name;
    Result immediate;
    Result displayList;
    bool hasDisplayList = false;
};

static void onShot(const unsigned char* rgba, int width, int height, void* user) {
    Shot* shot = static_cast<Shot*>(user);
    shot->rgba.assign(rgba, rgba + (size_t)width * height * 4);
    shot->width = width;
    shot->height = height;
    shot->done.store(true, std::memory_order_release);
}

static std::string flatName(std::string name) {
    for (char& c : name) {
        if (c == '/' || c == '@') {
            c = '_';
        }
    }
    return name;
}

static std::vector<std::vector<unsigned char>>& listArena() {
    static std::vector<std::vector<unsigned char>> arena;
    return arena;
}

static bool loadList(const char* name, unsigned char*& aligned, unsigned& size) {
    std::string path = std::string(GXT_EXPECTED_DIR) + "/" + name + ".dl";
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        return false;
    }
    std::fseek(f, 0, SEEK_END);
    const long length = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    listArena().emplace_back((size_t)length + 32, 0);
    unsigned char* data = listArena().back().data();
    aligned = data + ((32 - ((uintptr_t)data & 31)) & 31);
    size = (unsigned)length;
    const bool ok = std::fread(aligned, 1, (size_t)length, f) == (size_t)length;
    std::fclose(f);
    return ok;
}

static int warmupFrames() {
    const char* env = std::getenv("GXT_WARMUP");
    return env ? std::atoi(env) : GXT_WARMUP_FRAMES;
}

static uint64_t hashRgba(const std::vector<unsigned char>& rgba) {
    uint64_t h = 0xcbf29ce484222325ull;
    const unsigned char* p = rgba.data();
    for (size_t i = 0, n = rgba.size(); i < n; i++) {
        h ^= p[i];
        h *= 0x100000001b3ull;
    }
    return h;
}

static bool capture(const GxtTest* test, const unsigned char* list, unsigned size, Shot& shot) {
    shot.done.store(false, std::memory_order_release);
    bool requested = false;
    const bool settle = !std::getenv("GXT_WARMUP");
    bool havePrev = false;
    uint64_t prevHash = 0;
    for (int frame = 0; frame < 600; frame++) {
        if (shot.done.load(std::memory_order_acquire)) {
            const uint64_t h = hashRgba(shot.rgba);
            if (s_replay || !settle || (havePrev && h == prevHash)) {
                return true;
            }
            prevHash = h;
            havePrev = true;
            shot.done.store(false, std::memory_order_release);
            requested = false;
        }
        rainfall::renderer::processEvents();
        if (!rainfall::renderer::beginFrame()) {
            continue;
        }
        GXInvalidateTexAll();
        if (list) {
            gxt_baseline();
            GXCallDisplayList(list, size);
        } else {
            gxt_run(test);
        }
        if (frame >= warmupFrames() && !requested) {
            requested = rainfall::renderer::requestScreenshot(onShot, &shot);
#if RAINFALL_DEV_MODE
            if (requested && s_replay) {
                std::string path;
                if (s_exportDir) {
                    std::string name = test->name;
                    std::replace(name.begin(), name.end(), '/', '_');
                    path = std::string(s_exportDir) + "/" + name + (list ? "_dl.rff" : ".rff");
                }
                rainfall::dev::frameReplayRequest(path.c_str());
            }
#endif
        }
        rainfall::renderer::endFrame();
    }
    return !shot.rgba.empty();
}

static int channelError(const unsigned char* a, const unsigned char* b) {
    int worst = 0;
    for (int c = 0; c < 3; c++) {
        worst = std::max(worst, std::abs(a[c] - b[c]));
    }
    return worst;
}

static Diff compare(const unsigned char* ref, const unsigned char* got, int w, int h, std::vector<unsigned char>& image) {
    Diff d;
    image.assign((size_t)w * h * 3, 0);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const unsigned char* r = ref + ((size_t)y * w + x) * 3;
            const unsigned char* g = got + ((size_t)y * w + x) * 4;
            unsigned char* out = &image[((size_t)y * w + x) * 3];
            const int err = channelError(r, g);
            d.maxError = std::max(d.maxError, err);
            if (err <= kTolerance) {
                out[0] = r[0] / 3;
                out[1] = r[1] / 3;
                out[2] = r[2] / 3;
                continue;
            }
            bool edge = false;
            for (int dy = -1; dy <= 1 && !edge; dy++) {
                for (int dx = -1; dx <= 1 && !edge; dx++) {
                    const int nx = x + dx;
                    const int ny = y + dy;
                    if ((dx || dy) && nx >= 0 && ny >= 0 && nx < w && ny < h) {
                        edge = channelError(r, ref + ((size_t)ny * w + nx) * 3) > kTolerance;
                    }
                }
            }
            d.bad++;
            (edge ? d.edge : d.interior)++;
            d.minX = std::min(d.minX, x);
            d.minY = std::min(d.minY, y);
            d.maxX = std::max(d.maxX, x);
            d.maxY = std::max(d.maxY, y);
            out[0] = 255;
            out[1] = edge ? 255 : 0;
            out[2] = 0;
        }
    }
    return d;
}

static Result check(const std::string& label, const std::string& expectedName, const Shot& shot) {
    Result result;
    result.ran = true;

    const std::string path = std::string(GXT_EXPECTED_DIR) + "/" + expectedName + ".png";
    int ew = 0, eh = 0, ec = 0;
    unsigned char* ref = stbi_load(path.c_str(), &ew, &eh, &ec, 3);
    if (!ref) {
        result.problem = "no reference frame, run dolphin/bake.sh";
        return result;
    }
    if (ew != shot.width || eh != shot.height) {
        result.problem = "frame is " + std::to_string(shot.width) + "x" + std::to_string(shot.height) + ", reference is " +
                         std::to_string(ew) + "x" + std::to_string(eh);
        stbi_image_free(ref);
        return result;
    }

    std::vector<unsigned char> image;
    result.diff = compare(ref, shot.rgba.data(), ew, eh, image);
    stbi_image_free(ref);
    result.ok = result.diff.bad == 0;

    if (const char* dir = std::getenv("GXT_ACTUAL_DIR")) {
        const std::string actual = std::string(dir) + "/actual_" + flatName(label) + ".png";
        stbi_write_png(actual.c_str(), ew, eh, 4, shot.rgba.data(), ew * 4);
    }
    if (!result.ok) {
        const char* dir = std::getenv("GXT_DIFF_DIR");
        result.diffImage = std::string(dir ? dir : "/tmp") + "/diff_" + flatName(label) + ".png";
        stbi_write_png(result.diffImage.c_str(), ew, eh, 3, image.data(), ew * 3);
    }
    return result;
}

static bool useColor() {
    return isatty(STDOUT_FILENO) && !std::getenv("NO_COLOR");
}

static std::string paint(const char* code, const std::string& text) {
    return useColor() ? std::string("\x1b[") + code + "m" + text + "\x1b[0m" : text;
}

static std::string cell(const Result& r) {
    if (!r.ran) {
        return paint("2", "-");
    }
    if (!r.problem.empty()) {
        return paint("31", "error");
    }
    return r.ok ? paint("32", "pass") : paint("31", std::to_string(r.diff.bad) + " px off");
}

static size_t visibleLength(const std::string& s) {
    size_t n = 0;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\x1b') {
            while (i < s.size() && s[i] != 'm') {
                i++;
            }
        } else {
            n++;
        }
    }
    return n;
}

static void pad(const std::string& s, size_t width) {
    std::printf("%s%*s", s.c_str(), (int)(width > visibleLength(s) ? width - visibleLength(s) : 0), "");
}

static void describe(const std::string& label, const Result& r) {
    std::printf("  %s\n", label.c_str());
    if (!r.problem.empty()) {
        std::printf("    %s\n", r.problem.c_str());
        return;
    }
    std::printf("    %d px off: %d inside shapes, %d along edges. Worst channel error %d.\n", r.diff.bad, r.diff.interior,
                r.diff.edge, r.diff.maxError);
    std::printf("    Region (%d,%d) to (%d,%d). Diff image: %s\n", r.diff.minX, r.diff.minY, r.diff.maxX, r.diff.maxY,
                r.diffImage.c_str());
}

static void report(const std::vector<SceneResult>& scenes, bool details) {
    size_t nameWidth = 5;
    for (const SceneResult& s : scenes) {
        nameWidth = std::max(nameWidth, s.name.size());
    }

    std::printf("\n");
    pad(paint("1", "scene"), nameWidth + 3);
    pad(paint("1", "immediate"), 14);
    std::printf("%s\n", paint("1", "display list").c_str());
    for (const SceneResult& s : scenes) {
        pad(s.name, nameWidth + 3);
        pad(cell(s.immediate), 14);
        std::printf("%s\n", cell(s.displayList).c_str());
    }

    int total = 0, passed = 0;
    for (const SceneResult& s : scenes) {
        for (const Result* r : {&s.immediate, &s.displayList}) {
            total += r->ran;
            passed += r->ran && r->ok;
        }
    }
    std::printf("\n%s\n", paint(passed == total ? "32" : "31", std::to_string(passed) + " of " + std::to_string(total) + " passed").c_str());

    if (passed == total) {
        return;
    }
    if (!details) {
        std::printf("%s\n", paint("2", "Run a single scene or area, or set GXT_DETAILS=1, for what differs in each failure.").c_str());
        return;
    }

    bool header = false;
    for (const SceneResult& s : scenes) {
        const std::pair<const char*, const Result*> runs[] = {{"", &s.immediate}, {" (display list)", &s.displayList}};
        for (const auto& [suffix, r] : runs) {
            if (r->ran && !r->ok) {
                std::printf("%s", header ? "" : "\n");
                header = true;
                describe(s.name + suffix, *r);
            }
        }
    }
}

struct Backend {
    const char* name;
    rainfall::backend::Choice choice;
};

constexpr Backend kBackends[] = {
#if defined(__APPLE__)
    {"metal", rainfall::backend::Choice::Auto},
#else
    {"vulkan", rainfall::backend::Choice::Vulkan},
    {"opengl", rainfall::backend::Choice::Opengl},
#endif
};

static const char* selfExePath(char* buf, uint32_t buflen) {
#if defined(__APPLE__)
    if (_NSGetExecutablePath(buf, &buflen) != 0)
        return nullptr;
    return buf;
#else
    (void)buf;
    (void)buflen;
    return "/proc/self/exe";
#endif
}

static const Backend* findBackend(const char* name) {
    for (const Backend& b : kBackends) {
        if (std::strcmp(b.name, name) == 0) {
            return &b;
        }
    }
    return nullptr;
}

static std::string readFile(const std::string& path) {
    std::string out;
    if (std::FILE* f = std::fopen(path.c_str(), "r")) {
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
            out.append(buf, n);
        }
        std::fclose(f);
    }
    return out;
}

static void mergeJson(const char* path, const std::vector<std::string>& parts) {
    std::FILE* f = std::fopen(path, "w");
    if (!f) {
        return;
    }
    std::fprintf(f, "{\n");
    bool first = true;
    for (const std::string& part : parts) {
        const size_t open = part.find('{');
        const size_t close = part.rfind('}');
        if (open == std::string::npos || close == std::string::npos || close <= open) {
            continue;
        }
        std::string body = part.substr(open + 1, close - open - 1);
        const size_t begin = body.find_first_not_of(" \n");
        const size_t end = body.find_last_not_of(" \n");
        if (begin == std::string::npos) {
            continue;
        }
        std::fprintf(f, "%s%s", first ? "" : ",\n", body.substr(begin, end - begin + 1).c_str());
        first = false;
    }
    std::fprintf(f, "\n}\n");
    std::fclose(f);
}

static int runAllBackends(int argc, char** argv) {
    const char* only = std::getenv("GXT_BACKEND");
    const char* jsonPath = std::getenv("GXT_JSON");
    std::vector<std::string> parts;
    int status = 0;
    bool first = true;

    for (const Backend& b : kBackends) {
        if (only && std::strcmp(only, "all") != 0 && std::strcmp(only, b.name) != 0) {
            continue;
        }
        std::printf("%s== %s ==\n", first ? "" : "\n", b.name);
        std::fflush(stdout);

        const std::string part = jsonPath ? std::string(jsonPath) + "." + b.name : "";
        const pid_t pid = fork();
        if (pid == 0) {
            setenv("GXT_BACKEND", b.name, 1);
            if (jsonPath) {
                setenv("GXT_JSON", part.c_str(), 1);
            }
            char exeBuf[4096];
            const char* exe = selfExePath(exeBuf, sizeof(exeBuf));
            if (exe)
                execv(exe, argv);
            std::fprintf(stderr, "pluviometer: execv failed for backend %s\n", b.name);
            _exit(127);
        }
        int wstatus = 0;
        if (pid < 0) {
            std::fprintf(stderr, "pluviometer: fork failed for backend %s\n", b.name);
            status = 2;
        } else if (waitpid(pid, &wstatus, 0) < 0) {
            std::fprintf(stderr, "pluviometer: waitpid failed for backend %s\n", b.name);
            status = 2;
        } else if (!WIFEXITED(wstatus)) {
            std::fprintf(stderr, "pluviometer: backend %s did not exit cleanly\n", b.name);
            status = 2;
        } else {
            const int code = WEXITSTATUS(wstatus);
            std::fprintf(stderr, "pluviometer: backend %s exited %d\n", b.name, code);
            if (code != 0)
                status = std::max(status, code);
        }
        if (jsonPath) {
            std::string text = readFile(part);
            if (text.empty()) {
                std::fprintf(stderr, "pluviometer: backend %s produced no JSON (%s)\n", b.name,
                             part.c_str());
            }
            if (!first) {
                std::string out;
                for (size_t i = 0; i < text.size(); i++) {
                    out += text[i];
                    if (text.compare(i, 4, "\": {") == 0) {
                        out.insert(out.size() - 1, std::string("[") + b.name + "]");
                    }
                }
                text = out;
            }
            parts.push_back(text);
            std::remove(part.c_str());
        }
        first = false;
    }
    if (jsonPath) {
        mergeJson(jsonPath, parts);
    }
    (void)argc;
    return status;
}

#if RAINFALL_DEV_MODE
static void writeReplayJson(std::FILE* f, const rainfall::dev::FrameReplayResult& replay) {
    std::fprintf(f, ", \"replay_ok\": %s", replay.samples ? "true" : "false");
    if (!replay.samples)
        return;

    std::fprintf(f, ", \"hash\": \"%016llx\", \"draws\": %u, \"copies\": %u, \"uniform_bytes\": %u"
                    ", \"samples\": %u, \"p10_us\": %.3f, \"median_us\": %.3f, \"p90_us\": %.3f",
                 static_cast<unsigned long long>(replay.pixelHash), replay.draws, replay.copies,
                 replay.uniformBytes, replay.samples, replay.p10Us, replay.medianUs, replay.p90Us);
    if (replay.gpuSamples)
        std::fprintf(f, ", \"gpu_samples\": %u, \"gpu_p10_us\": %.3f, \"gpu_median_us\": %.3f, "
                        "\"gpu_p90_us\": %.3f", replay.gpuSamples, replay.gpuP10Us,
                     replay.gpuMedianUs, replay.gpuP90Us);
    if (replay.sustainedUs > 0)
        std::fprintf(f, ", \"sustained_us\": %.3f", replay.sustainedUs);
    std::fprintf(f, ", \"commands\": {");
    const char* separator = "";
    for (const auto& [name, count] : replay.commands) {
        std::fprintf(f, "%s\"%.*s\": %u", separator, int(name.size()), name.data(), count);
        separator = ", ";
    }
    std::fputc('}', f);
}
#endif

static void writeJson(const char* path, const std::vector<SceneResult>& scenes) {
    std::FILE* f = std::fopen(path, "w");
    if (!f) {
        return;
    }
    std::fprintf(f, "{\n");
    bool first = true;
    for (const SceneResult& s : scenes) {
        const std::pair<const char*, const Result*> runs[] = {{"", &s.immediate}, {"@dl", &s.displayList}};
        for (const auto& [suffix, r] : runs) {
            if (!r->ran) {
                continue;
            }
            std::fprintf(f, "%s  \"%s%s\": {\"ok\": %s, \"bad\": %d", first ? "" : ",\n", s.name.c_str(), suffix,
                         r->ok ? "true" : "false", r->ok ? 0 : r->diff.bad);
#if RAINFALL_DEV_MODE
            if (s_replay)
                writeReplayJson(f, r->replay);
#endif
            std::fputc('}', f);
            first = false;
        }
    }
    std::fprintf(f, "\n}\n");
    std::fclose(f);
}

int main(int argc, char** argv) {
    const bool fromFile = argc > 1 && std::strcmp(argv[1], "--replay") == 0;
    const bool sustained = fromFile && argc == 4 && std::strcmp(argv[3], "--sustained") == 0;
    if (fromFile && ((!sustained && argc != 3) || s_exportDir || std::getenv("GXT_WINDOWED"))) {
        std::fprintf(stderr, "Usage: pluviometer --replay frame.rff [--sustained] (headless only)\n");
        return 2;
    }
    s_replay |= fromFile;
    const char* backendName = std::getenv("GXT_BACKEND");
    if (fromFile && !backendName) backendName = kBackends[0].name;
    const Backend* backend = backendName ? findBackend(backendName) : nullptr;
    if (!backend) {
        if (backendName && std::strcmp(backendName, "all") != 0) {
            std::fprintf(stderr, "unknown GXT_BACKEND '%s'\n", backendName);
            return 2;
        }
        return runAllBackends(argc, argv);
    }

    if (!std::getenv("GXT_WINDOWED")) {
#if defined(__APPLE__)
        setenv("SDL_VIDEO_DRIVER", "dummy", 0);
#else
        setenv("SDL_VIDEO_DRIVER", "offscreen", 0);
#endif
    }
    char exeBuf[4096];
    struct stat exeStat = {};
    if (const char* exe = selfExePath(exeBuf, sizeof(exeBuf)))
        stat(exe, &exeStat);
    static char cacheDirBuf[96];
    snprintf(cacheDirBuf, sizeof(cacheDirBuf), "/tmp/pluviometer_shader_cache_%llx_%llx",
             (unsigned long long)exeStat.st_mtime, (unsigned long long)exeStat.st_size);
    mkdir(cacheDirBuf, 0755);
    std::string cachePath = cacheDirBuf;
    struct stat frameStat = {};
    if (fromFile && stat(argv[2], &frameStat) == 0) {
        cachePath += "/frame_" + std::to_string(frameStat.st_ino) + "_" + std::to_string(frameStat.st_mtime);
        mkdir(cachePath.c_str(), 0755);
    }
    const char* cacheDir = cachePath.c_str();

    auto envOr = [](const char* key) -> const char* {
        const char* v = std::getenv(key);
        return (v && v[0]) ? v : "(unset)";
    };
    std::fprintf(stderr,
                 "pluviometer: backend=%s cache=%s\n"
                 "pluviometer: env GXT_WINDOWED=%s GXT_VERBOSE=%s SDL_VIDEO_DRIVER=%s "
                 "DISPLAY=%s XDG_RUNTIME_DIR=%s VK_ICD_FILENAMES=%s "
                 "VK_DRIVER_FILES=%s\n",
                 backend->name, cacheDir, envOr("GXT_WINDOWED"), envOr("GXT_VERBOSE"),
                 envOr("SDL_VIDEO_DRIVER"), envOr("DISPLAY"),
                 envOr("XDG_RUNTIME_DIR"), envOr("VK_ICD_FILENAMES"), envOr("VK_DRIVER_FILES"));

    rainfall::RendererConfig config = {};
    config.gameWidth = GXT_WIDTH;
    config.gameHeight = GXT_HEIGHT;
    config.windowWidth = GXT_WIDTH;
    config.windowHeight = GXT_HEIGHT;
    config.renderScale = 1.0f;
    config.windowMode = rainfall::WindowMode::Windowed;
    config.windowTitle = "pluviometer";
    config.shaderCacheDir = cacheDir;
    config.backendChoice = backend->choice;
    config.getClearColor = [](float* r, float* g, float* b, float* a) {
        *r = 0.0f;
        *g = 0.0f;
        *b = 0.0f;
        *a = 1.0f;
    };

#if !RAINFALL_DEV_MODE
    if (s_replay) {
        std::fprintf(stderr, "GXT_REPLAY requires RAINFALL_DEV_MODE=ON\n");
        return 2;
    }
#endif
    if (!std::getenv("GXT_VERBOSE") && !s_replay) {
        rainfall::logging::setMinLevel(rainfall::LogLevel::Error);
    }
    rainfall::renderer::setClipDepthRemapEnabled(1);
    rainfall::renderer::setPixelFormatEmulation(true);
    if (!rainfall::renderer::init(&config)) {
        std::fprintf(stderr, "pluviometer: renderer init failed for backend %s\n", backend->name);
        return 2;
    }
    std::fprintf(stderr, "pluviometer: renderer init ok for backend %s\n", backend->name);

#if RAINFALL_DEV_MODE
    if (fromFile) {
        const bool ok = rainfall::dev::replayFrameFile(argv[2], sustained);
        if (ok) {
            for (const auto& [name, count] : rainfall::dev::frameReplayResult().commands)
                std::fprintf(stderr, "  %.*s %u\n", int(name.size()), name.data(), count);
        }
        if (const char* path = std::getenv("GXT_JSON")) {
            SceneResult scene;
            scene.name = "frame";
            scene.immediate.ran = true;
            scene.immediate.ok = ok;
            scene.immediate.replay = rainfall::dev::frameReplayResult();
            writeJson(path, {scene});
        }
        rainfall::renderer::shutdown();
        return ok ? 0 : 1;
    }
#endif
    static unsigned char fifo[64 * 1024];
    GXInit(fifo, sizeof(fifo));

    std::vector<SceneResult> scenes;
    for (int t = 0; t < gxt_all_count; t++) {
        const GxtTest* test = gxt_all[t];
        if (argc > 1) {
            bool wanted = false;
            for (int a = 1; a < argc; a++) {
                const size_t n = std::strlen(argv[a]);
                wanted = wanted || std::strcmp(argv[a], test->name) == 0 ||
                         (std::strncmp(argv[a], test->name, n) == 0 && test->name[n] == '/');
            }
            if (!wanted) {
                continue;
            }
        }

        SceneResult scene;
        scene.name = test->name;
        scene.hasDisplayList = test->displayList != 0;
        for (int mode = 0; mode < (scene.hasDisplayList ? 2 : 1); mode++) {
            Result& result = mode ? scene.displayList : scene.immediate;
            const std::string label = scene.name + (mode ? "@dl" : "");
            if (useColor()) {
                std::fprintf(stderr, "\r\x1b[2K%s", label.c_str());
            }

            unsigned char* list = nullptr;
            unsigned listSize = 0;
            if (mode && !loadList(test->name, list, listSize)) {
                result.ran = true;
                result.problem = "no recorded display list, run dolphin/bake.sh";
                continue;
            }

            Shot shot;
            if (!capture(test, list, listSize, shot)) {
                result.ran = true;
                result.problem = "no frame came back from the renderer";
                continue;
            }
            result = check(label, test->name, shot);
#if RAINFALL_DEV_MODE
            if (s_replay) {
                result.replay = rainfall::dev::frameReplayResult();
                if (!result.replay.samples || (s_exportDir && !result.replay.exported)) {
                    result.ok = false;
                    result.problem = "frame replay failed";
                }
            }
#endif
        }
        scenes.push_back(std::move(scene));
    }
    if (useColor()) {
        std::fprintf(stderr, "\r\x1b[2K");
    }

    rainfall::renderer::shutdown();
    if (const char* path = std::getenv("GXT_JSON")) {
        writeJson(path, scenes);
    }
    report(scenes, argc > 1 || std::getenv("GXT_DETAILS"));

    bool failed = scenes.empty();
    for (const SceneResult& s : scenes) {
        failed = failed || (s.immediate.ran && !s.immediate.ok) || (s.displayList.ran && !s.displayList.ok);
    }
    return failed ? 1 : 0;
}
