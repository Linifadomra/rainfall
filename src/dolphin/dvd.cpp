#include "dolphin/dvd.h"
#include "dolphin/gx/GXPriv.h"
#include "dolphin/types.h"
#include <algorithm>
#include <mutex>
#include <string.h>
#include <string>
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

#ifdef _WIN32
#define pc_strcasecmp _stricmp

static std::wstring pcUtf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), len);
    return out;
}

static std::string pcWideToUtf8(const wchar_t* w) {
    if (!w) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return std::string();
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), len, nullptr, nullptr);
    return out;
}
#else
#define pc_strcasecmp strcasecmp
#include <dirent.h>
#include <sys/stat.h>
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
#ifdef _WIN32
    return path;
#else
    if (path.empty()) return path;

    {
        std::lock_guard<std::mutex> lock(s_pathCacheMutex);
        if (auto it = s_normalizedPathCache.find(path); it != s_normalizedPathCache.end())
            return it->second;
    }

    std::string result;
    std::string parent;
    if (path.front() == '/') {
        result = "/";
        parent = "/";
    }

    size_t i = (path.front() == '/') ? 1 : 0;
    while (i < path.size()) {
        while (i < path.size() && path[i] == '/')
            ++i;
        if (i >= path.size())
            break;

        size_t start = i;
        while (i < path.size() && path[i] != '/')
            ++i;
        std::string match = path.substr(start, i - start);

        DIR* dir = opendir(parent.empty() ? "." : parent.c_str());
        if (dir) {
            struct dirent* entry;
            while ((entry = readdir(dir)) != nullptr) {
                if (pc_strcasecmp(entry->d_name, match.c_str()) == 0) {
                    match = entry->d_name;
                    break;
                }
            }
            closedir(dir);
        }

        if (!result.empty() && result.back() != '/')
            result += '/';
        result += match;
        parent = result;
    }

    {
        std::lock_guard<std::mutex> lock(s_pathCacheMutex);
        s_normalizedPathCache[path] = result;
    }
    return result;
#endif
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

s32 DVDConvertPathToEntrynum(const char* path) {
    if (!path) return -1;

    for (int i = 0; i < g_dvdEntryCount; i++) {
        if (g_dvdPathTable[i] && strcmp(g_dvdPathTable[i], path) == 0) {
            return i;
        }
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

struct PcOpenDir {
    std::string fullPath;
    std::string nameBuf;
    bool valid   = false;
    bool started = false;
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
    WIN32_FIND_DATAW findData {};
#else
    DIR* dir = nullptr;
#endif
};

static std::mutex s_dirMutex;
static std::unordered_map<DVDDir*, PcOpenDir> s_openDirs;

static void pcDirCloseHandle(PcOpenDir& st) {
#ifdef _WIN32
    if (st.handle != INVALID_HANDLE_VALUE) {
        FindClose(st.handle);
        st.handle = INVALID_HANDLE_VALUE;
    }
#else
    if (st.dir) {
        closedir(st.dir);
        st.dir = nullptr;
    }
#endif
    st.valid = false;
}

static bool pcDirOpenHandle(PcOpenDir& st, const std::string& full) {
    st.fullPath = full;
    st.started  = false;
#ifdef _WIN32
    std::wstring pattern = pcUtf8ToWide(full + "\\*");
    st.handle            = FindFirstFileW(pattern.c_str(), &st.findData);
    st.valid             = (st.handle != INVALID_HANDLE_VALUE);
    return st.valid;
#else
    st.dir   = opendir(full.c_str());
    st.valid = (st.dir != nullptr);
    return st.valid;
#endif
}

// Fills outName/outIsDir with the next entry; returns false once exhausted.
static bool pcDirNext(PcOpenDir& st, std::string& outName, bool& outIsDir) {
    if (!st.valid)
        return false;
#ifdef _WIN32
    for (;;) {
        if (st.started) {
            if (!FindNextFileW(st.handle, &st.findData)) {
                st.valid = false;
                return false;
            }
        }
        st.started = true;

        outName = pcWideToUtf8(st.findData.cFileName);
        if (outName == "." || outName == "..")
            continue;
        outIsDir = (st.findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        return true;
    }
#else
    for (;;) {
        struct dirent* entry = readdir(st.dir);
        if (!entry) {
            st.valid = false;
            return false;
        }
        outName = entry->d_name;
        if (outName == "." || outName == "..")
            continue;

        std::string child = st.fullPath;
        if (!child.empty() && child.back() != '/')
            child += '/';
        child += outName;
        struct stat stbuf {};
        outIsDir = (stat(child.c_str(), &stbuf) == 0 && S_ISDIR(stbuf.st_mode));
        return true;
    }
#endif
}

BOOL DVDOpenDir(const char* dirName, DVDDir* dir) {
    if (!dir || !dirName)
        return FALSE;

    std::string full = BuildFullPath(dirName);

    std::lock_guard<std::mutex> lock(s_dirMutex);
    auto& st = s_openDirs[dir];
    pcDirCloseHandle(st);
    if (!pcDirOpenHandle(st, full))
        return FALSE;

    dir->entryNum = 0;
    dir->location = 0;
    dir->next     = 0;
    return TRUE;
}

BOOL DVDFastOpenDir(s32 entrynum, DVDDir* dir) {
    const char* path = DVDGetPathFromEntrynum(entrynum);
    if (!path)
        return FALSE;
    return DVDOpenDir(path, dir);
}

int DVDReadDir(DVDDir* dir, DVDDirEntry* dirent) {
    if (!dir || !dirent)
        return 0;

    std::lock_guard<std::mutex> lock(s_dirMutex);
    auto it = s_openDirs.find(dir);
    if (it == s_openDirs.end() || !it->second.valid)
        return 0;

    PcOpenDir& st = it->second;
    std::string name;
    bool isDir = false;
    if (!pcDirNext(st, name, isDir))
        return 0;

    st.nameBuf       = name;
    dirent->name     = st.nameBuf.data();
    dirent->entryNum = dir->next++;
    dirent->isDir    = isDir ? TRUE : FALSE;
    return 1;
}

int DVDCloseDir(DVDDir* dir) {
    if (!dir)
        return 0;
    std::lock_guard<std::mutex> lock(s_dirMutex);
    auto it = s_openDirs.find(dir);
    if (it != s_openDirs.end()) {
        pcDirCloseHandle(it->second);
        s_openDirs.erase(it);
    }
    return 0;
}

void DVDRewindDir(DVDDir* dir) {
    if (!dir)
        return;
    std::lock_guard<std::mutex> lock(s_dirMutex);
    auto it = s_openDirs.find(dir);
    if (it == s_openDirs.end())
        return;

    PcOpenDir& st = it->second;
    std::string full = st.fullPath;
    pcDirCloseHandle(st);
    if (pcDirOpenHandle(st, full))
        dir->next = dir->location;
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
