#include "dolphin/dvd.h"
#include "dolphin/gx/GXPriv.h"
#include "dolphin/types.h"
#include <algorithm>
#include <filesystem>
#include <mutex>
#include <string.h>
#include <string>
#include <string_view>
#include <unordered_map>

#include "rainfall/platform/macros.h"
#include "rainfall/utility/helpers.hpp"

#ifdef _WIN32
#include "rainfall/utility/pc_windows.h"

static FILE* pc_fopen(const char* path, const char* mode) {
    wchar_t wpath[1024];
    wchar_t wmode[16];
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 1024);
    MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode, 16);
    return _wfopen(wpath, wmode);
}
#else
#define pc_fopen(path, mode) fopen(path, mode)
#endif

static char g_dvdRootPath[512] = ".";
static BOOL g_dvdInitialized = FALSE;

void DVDSetRoot(const char* path) {
    strncpy(g_dvdRootPath, path, sizeof(g_dvdRootPath) - 1);
    g_dvdRootPath[sizeof(g_dvdRootPath) - 1] = '\0';
}

extern "C" const char* DVDGetRoot() {
    return g_dvdRootPath;
}

void DVDInit() {
    ASSERTMSGLINE(34, strcmp(g_dvdRootPath, ".") != 0, "DVD root set to `.` Did you forget to call DVDSetRoot()?");
    g_dvdInitialized = TRUE;
}

static std::unordered_map<std::string, std::string> s_normalizedPathCache;
static std::mutex s_pathCacheMutex;

std::string rainfall::utils::normalizePathCasing(const std::string& path) {
    if (path.empty()) return path;

    {
        std::lock_guard<std::mutex> lock(s_pathCacheMutex);
        if (auto it = s_normalizedPathCache.find(path); it != s_normalizedPathCache.end())
            return it->second;
    }

#ifdef __3DS__
    if (std::error_code ec; std::filesystem::exists(path, ec) && !ec) {
        std::lock_guard<std::mutex> lock(s_pathCacheMutex);
        s_normalizedPathCache[path] = path;
        return path;
    }
#endif

    std::filesystem::path result = path.front() == '/' ? "/" : "";
    std::filesystem::path parent = result;
    const std::filesystem::path relative = std::filesystem::path(path).relative_path();

    for (const auto& part : relative) {
        std::string match = part.string();

        if (std::error_code ec;
            std::filesystem::exists(parent, ec) && !ec) {
            for (const auto& entry : std::filesystem::directory_iterator(parent, ec)) {
                std::string name = entry.path().filename().string();
                if (strcasecmp(name.c_str(), match.c_str()) == 0) {
                    match = std::move(name);
                    break;
                }
            }
        }

        result /= match;
        parent /= match;
    }

    std::string normalized = result.string();

    std::lock_guard<std::mutex> lock(s_pathCacheMutex);
    s_normalizedPathCache[path] = normalized;
    return normalized;
}

static std::string BuildFullPath(const char* gamePath) {
    std::string_view gp(gamePath);

    bool hasFilesPrefix =
        gp.starts_with("files/") || gp.starts_with("files\\") ||
        gp.starts_with("/files/") || gp.starts_with("/files\\");

    bool leadingSlash = !gp.empty() && gp.front() == '/';

    std::string full = g_dvdRootPath;
    if (!hasFilesPrefix) full += leadingSlash ? "/files" : "/files/";
    else if (!leadingSlash) full += '/';

    full += gp;

#ifdef _WIN32
    std::replace(full.begin(), full.end(), '/', '\\');
    return full;
#else
    return rainfall::utils::normalizePathCasing(full);
#endif
}

BOOL DVDOpen(const char* fileName, DVDFileInfo* fileInfo) {
    std::string fullPath = BuildFullPath(fileName);

    FILE* fp = pc_fopen(fullPath.c_str(), "rb");
    if (!fp) return FALSE;

    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    if (size < 0) {
        fclose(fp);
        return FALSE;
    }

    *fileInfo = {};
    fileInfo->startAddr = 0;
    fileInfo->length = static_cast<u32>(size);
    fileInfo->pcFileHandle = fp;

    return TRUE;
}

BOOL DVDClose(DVDFileInfo* fileInfo) {
    if (fileInfo->pcFileHandle) {
        fclose((FILE*)fileInfo->pcFileHandle);
        fileInfo->pcFileHandle = NULL;
    }
    return TRUE;
}

s32 DVDReadPrio(DVDFileInfo* fileInfo, void* buffer, s32 length, s32 offset, s32 prio) {
    if (!fileInfo->pcFileHandle) return -1;

    FILE* fp = (FILE*)fileInfo->pcFileHandle;
    fseek(fp, offset, SEEK_SET);
    size_t bytesRead = fread(buffer, 1, length, fp);

    return (s32)bytesRead;
}

s32 DVDRead(DVDFileInfo* fileInfo, void* buffer, s32 length, s32 offset) {
    return DVDReadPrio(fileInfo, buffer, length, offset, 2);
}

BOOL DVDReadAsyncPrio(DVDFileInfo* fileInfo, void* buffer, s32 length, s32 offset,
                      DVDCallback callback, s32 prio) {
    s32 result = DVDReadPrio(fileInfo, buffer, length, offset, prio);
    if (callback) {
        callback(result, fileInfo);
    }
    return result >= 0;
}

static char* g_dvdPathTable[4096] = { nullptr };
static int g_dvdEntryCount = 0;

struct DvdPathHash {
    using is_transparent = void;
    size_t operator()(std::string_view path) const {
        return std::hash<std::string_view>{}(path);
    }
};

static std::unordered_map<std::string, s32, DvdPathHash, std::equal_to<>> g_dvdEntryLookup;
static std::mutex g_dvdEntryMutex;

s32 DVDConvertPathToEntrynum(const char* path) {
    if (!path) return -1;

    const std::string_view key(path);

    std::lock_guard<std::mutex> lock(g_dvdEntryMutex);

    if (auto it = g_dvdEntryLookup.find(key); it != g_dvdEntryLookup.end()) {
        return it->second;
    }

    if (g_dvdEntryCount < 4096) {
        s32 entryNum = g_dvdEntryCount++;
        g_dvdPathTable[entryNum] = strdup(path);
        g_dvdEntryLookup.emplace(std::string(key), entryNum);
        return entryNum;
    }

    return -1;
}

extern "C" const char* DVDGetPathFromEntrynum(s32 entryNum) {
    std::lock_guard<std::mutex> lock(g_dvdEntryMutex);
    if (entryNum >= 0 && entryNum < g_dvdEntryCount) {
        return g_dvdPathTable[entryNum];
    }
    return nullptr;
}

DVDDiskID* DVDGetCurrentDiskID() {
    static DVDDiskID diskID = {
        {'G', 'Z', '2', 'E'},
        {'0', '1'},
        0,
        0x99,
        0,
        0,
        {0}
    };
    return &diskID;
}

BOOL DVDFastOpen(s32 entrynum, DVDFileInfo* fileInfo) {
    const char* path = DVDGetPathFromEntrynum(entrynum);
    if (!path) return FALSE;
    return DVDOpen(path, fileInfo);
}

s32 DVDGetFileInfoStatus(const DVDFileInfo* fileInfo) { return 0; }
BOOL DVDPrepareStreamAsync(DVDFileInfo* fileInfo, u32 length, u32 offset, DVDCallback callback) { return FALSE; }
s32 DVDGetTransferredSize(DVDFileInfo* fileInfo) { return 0; }
extern "C" s32 DVDCancel(volatile DVDCommandBlock* block) { (void)block; return 0; }

BOOL DVDOpenDir(const char* dirName, DVDDir* dir) {
    (void)dirName;
    if (dir) {
        dir->entryNum = 0;
        dir->location = 0;
        dir->next = 0;
    }
    return FALSE;
}

BOOL DVDFastOpenDir(s32 entrynum, DVDDir* dir) {
    (void)entrynum;
    if (dir) {
        dir->entryNum = 0;
        dir->location = 0;
        dir->next = 0;
    }
    return FALSE;
}

int DVDReadDir(DVDDir* dir, DVDDirEntry* dirent) {
    (void)dir;
    (void)dirent;
    return 0;
}

int DVDCloseDir(DVDDir* dir) {
    (void)dir;
    return 0;
}

void DVDRewindDir(DVDDir* dir) {
    if (dir) dir->next = dir->location;
}

BOOL DVDChangeDir(const char* dirName) {
    (void)dirName;
    return TRUE;
}

BOOL DVDGetCurrentDir(char* path, u32 maxlen) {
    if (path && maxlen > 0) {
        path[0] = '/';
        path[1] = '\0';
    }
    return TRUE;
}

s32 DVDGetCommandBlockStatus(const DVDCommandBlock* block) {
    (void)block;
    return 0;
}

s32 DVDGetDriveStatus() {
    return 0;
}

BOOL DVDCheckDisk() {
    return TRUE;
}
