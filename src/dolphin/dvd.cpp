#include "dolphin/dvd.h"
#include "rainfall/dvd_hook.hpp"
#include "dolphin/gx/GXPriv.h"
#include "dolphin/types.h"
#include <algorithm>
#include <filesystem>
#include <mutex>
#include <string.h>
#include <string>
#include <unordered_map>
#include <vector>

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

namespace rainfall::utils {
std::string normalizePathCasing(const std::string& path) {
    if (path.empty()) return path;

    {
        std::lock_guard<std::mutex> lock(s_pathCacheMutex);
        if (auto it = s_normalizedPathCache.find(path); it != s_normalizedPathCache.end())
            return it->second;
    }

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

std::string getFullPath(const std::string& gamePath) {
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
    return normalizePathCasing(full);
#endif
}

}

namespace {
const rainfall::DvdFileHook* s_dvdFileHook = nullptr;
} // namespace

namespace rainfall {

void setDvdFileHook(const DvdFileHook* hook) {
    s_dvdFileHook = hook;
}

const DvdFileHook* getDvdFileHook() {
    return s_dvdFileHook;
}

} // namespace rainfall

BOOL DVDOpen(const char* fileName, DVDFileInfo* fileInfo) {
    if (s_dvdFileHook && s_dvdFileHook->openFile) {
        void* handle = nullptr;
        u32 length = 0;
        if (!s_dvdFileHook->openFile(fileName, &handle, &length)) {
            return FALSE;
        }
        *fileInfo = {};
        fileInfo->startAddr = 0;
        fileInfo->length = length;
        fileInfo->pcFileHandle = static_cast<FILE*>(handle);
        return TRUE;
    }

    std::string fullPath = rainfall::utils::getFullPath(fileName);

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
        if (s_dvdFileHook && s_dvdFileHook->closeFile) {
            s_dvdFileHook->closeFile(fileInfo->pcFileHandle);
        } else {
            fclose((FILE*)fileInfo->pcFileHandle);
        }
        fileInfo->pcFileHandle = NULL;
    }
    return TRUE;
}

s32 DVDReadPrio(DVDFileInfo* fileInfo, void* buffer, s32 length, s32 offset, s32 prio) {
    if (!fileInfo->pcFileHandle) return -1;

    if (s_dvdFileHook && s_dvdFileHook->readFile) {
        return s_dvdFileHook->readFile(fileInfo->pcFileHandle, buffer, length, offset);
    }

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

s32 DVDConvertPathToEntrynum(const char* path) {
    if (!path) return -1;

    for (int i = 0; i < g_dvdEntryCount; i++) {
        if (g_dvdPathTable[i] && strcmp(g_dvdPathTable[i], path) == 0) {
            return i;
        }
    }

    if (s_dvdFileHook && s_dvdFileHook->exists) {
        if (!s_dvdFileHook->exists(path)) {
            return -1;
        }
    } else {
        std::string fullPath = rainfall::utils::getFullPath(path);
        FILE* fp = pc_fopen(fullPath.c_str(), "rb");
        if (!fp) {
            return -1;
        }
        fclose(fp);
    }

    if (g_dvdEntryCount < 4096) {
        int entryNum = g_dvdEntryCount++;
        g_dvdPathTable[entryNum] = strdup(path);
        return entryNum;
    }

    return -1;
}

extern "C" const char* DVDGetPathFromEntrynum(s32 entryNum) {
    if (entryNum >= 0 && entryNum < g_dvdEntryCount) {
        return g_dvdPathTable[entryNum];
    }
    return nullptr;
}

static DVDDiskID s_diskId = {
    {'G', 'Z', '2', 'E'},
    {'0', '1'},
    0,
    0x99,
    0,
    0,
    {0}
};

DVDDiskID* DVDGetCurrentDiskID() {
    return &s_diskId;
}

void DVDSetCurrentDiskID(const DVDDiskID* id) {
    if (id) {
        s_diskId = *id;
    }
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

namespace {

struct DirListing {
    std::vector<std::pair<std::string, bool>> entries;
};

std::unordered_map<u32, DirListing> s_dirListings;
std::mutex s_dirMutex;
u32 s_nextDirHandle = 1;

}  // namespace

BOOL DVDOpenDir(const char* dirName, DVDDir* dir) {
    if (dir == nullptr || dirName == nullptr) {
        return FALSE;
    }

    dir->entryNum = 0;
    dir->location = 0;
    dir->next = 0;

    DirListing listing;
    if (s_dvdFileHook && s_dvdFileHook->listDir) {
        if (!s_dvdFileHook->listDir(dirName, listing.entries)) {
            return FALSE;
        }
    } else {
        std::error_code ec;
        const std::filesystem::path fullPath = rainfall::utils::getFullPath(dirName);
        if (!std::filesystem::is_directory(fullPath, ec) || ec) {
            return FALSE;
        }

        for (const auto& entry : std::filesystem::directory_iterator(fullPath, ec)) {
            std::error_code entryEc;
            listing.entries.emplace_back(entry.path().filename().string(), entry.is_directory(entryEc));
        }
    }
    std::sort(listing.entries.begin(), listing.entries.end());

    std::lock_guard<std::mutex> lock(s_dirMutex);
    const u32 handle = s_nextDirHandle++;
    s_dirListings.emplace(handle, std::move(listing));
    dir->entryNum = handle;
    return TRUE;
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
    if (dir == nullptr || dirent == nullptr) {
        return 0;
    }

    std::lock_guard<std::mutex> lock(s_dirMutex);
    auto it = s_dirListings.find(dir->entryNum);
    if (it == s_dirListings.end() || dir->next >= it->second.entries.size()) {
        return 0;
    }

    auto& entry = it->second.entries[dir->next];
    dirent->entryNum = dir->next;
    dirent->isDir = entry.second ? TRUE : FALSE;
    dirent->name = const_cast<char*>(entry.first.c_str());
    dir->next++;
    return 1;
}

int DVDCloseDir(DVDDir* dir) {
    if (dir == nullptr) {
        return 0;
    }

    std::lock_guard<std::mutex> lock(s_dirMutex);
    s_dirListings.erase(dir->entryNum);
    dir->entryNum = 0;
    return 1;
}

void DVDRewindDir(DVDDir* dir) {
    if (dir) dir->next = 0;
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

BOOL DVDCheckDiskAsync(DVDCommandBlock* block, DVDCBCallback callback) {
    if (callback) {
        callback(0, block);
    }
    return TRUE;
}
