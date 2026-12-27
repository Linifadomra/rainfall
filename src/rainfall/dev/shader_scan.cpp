#include "rainfall/dev/shader_scan.h"
#include "rainfall/heap_diag.h"
#include "rainfall/log.h"
#include "dolphin/dvd.h"

#if RAINFALL_DEV_MODE

#include <deque>
#include <vector>

namespace rainfall::dev {
inline constexpr size_t kScanMaxOpen = 4;
inline constexpr int kScanReleaseDelay = 6;

struct ScanType {
    std::string extension;
    ShaderScanCreate create;
};

struct ScanItem {
    ShaderScanFile file;
    ShaderScanCreate create;
    std::unique_ptr<ShaderScanJob> job;
    bool ready = false;
    bool drawn = false;
    int frame = 0;
};

static std::vector<ScanType> s_types;
static std::deque<ScanItem> s_queued;
static std::vector<ScanItem> s_open;
static ShaderScanProgress s_progress = {};
static u32 s_lastFrame = 0;
static bool s_firstFrameTurn = false;

static void scanAddFile(const std::string& directory, const std::string& name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos) return;

    for (const ScanType& type : s_types) {
        if (name.compare(dot, std::string::npos, type.extension) != 0) continue;
        s_queued.push_back({{directory, name.substr(0, dot)}, type.create});
        s_progress.total++;
    }
}

static void scanAddDirectory(const std::string& directory) {
    DVDDir dir;
    if (!DVDOpenDir(directory.c_str(), &dir)) {
        rainfall::logging::warn("shaderscan", "cannot open %s", directory.c_str());
        return;
    }

    DVDDirEntry entry;
    while (DVDReadDir(&dir, &entry)) {
        if (entry.isDir)
            scanAddDirectory(directory + entry.name + "/");
        else
            scanAddFile(directory, entry.name);
    }
    DVDCloseDir(&dir);
}

static void scanOpenJobs() {
    while (s_open.size() < kScanMaxOpen && !s_queued.empty()) {
        s_open.push_back(std::move(s_queued.front()));
        s_queued.pop_front();
        s_open.back().job = s_open.back().create(s_open.back().file);
    }
}

static bool scanAdvance(ScanItem& item) {
    if (!item.ready) {
        const ShaderScanState state = item.job->load();
        item.ready = state == ShaderScanState::Ready;
        if (state != ShaderScanState::Failed) return true;

        rainfall::logging::warn("shaderscan", "cannot load %s%s", item.file.directory.c_str(), item.file.name.c_str());
        s_progress.failed++;
        return false;
    }

    if (item.drawn) item.frame++;
    item.drawn = false;
    return item.frame < item.job->frameCount() + kScanReleaseDelay;
}

static void scanDrawItem(ScanItem& item) {
    if (!item.ready) return;
    if (item.frame == 0 && !s_firstFrameTurn) return;

    if (item.frame < item.job->frameCount())
        item.job->draw(item.frame);
    item.drawn = true;
}
} // namespace rainfall::dev


void rainfall::dev::shaderScanRegister(const char* extension, ShaderScanCreate create) {
    s_types.push_back({extension, std::move(create)});
}

void rainfall::dev::shaderScanStart(const char* directory) {
    scanAddDirectory(directory);
    rainfall::logging::info("shaderscan", "found %u jobs", s_progress.total);
}

void rainfall::dev::shaderScanDraw() {
    if (s_progress.done == s_progress.total) return;

    const u32 frame = rainfall::renderthread::framesSubmitted();
    if (frame != s_lastFrame) {
        s_lastFrame = frame;
        s_firstFrameTurn = !s_firstFrameTurn;
        for (size_t i = 0; i < s_open.size();) {
            if (scanAdvance(s_open[i])) {
                i++;
                continue;
            }
            s_open.erase(s_open.begin() + i);
            s_progress.done++;
        }
        scanOpenJobs();
    }

    for (ScanItem& item : s_open)
        scanDrawItem(item);

    if (s_progress.done == s_progress.total)
        rainfall::logging::info("shaderscan", "finished %u jobs, %u failed", s_progress.done, s_progress.failed);
}

rainfall::dev::ShaderScanProgress rainfall::dev::shaderScanGetProgress() { return s_progress; }

#endif
