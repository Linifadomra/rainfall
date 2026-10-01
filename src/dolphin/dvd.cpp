#include <SDL3/SDL_iostream.h>
#include <algorithm>
#include <mutex>
#include <stdexcept>
#include <string.h>
#include <string>
#include <string_view>
#include <unordered_map>
#include <filesystem>
#include <vector>

#include "dolphin/dvd.h"
#include "dolphin/types.h"

#include "rainfall/log.h"
#include "rainfall/dvd.hpp"
#include "siphon.hpp"

#include "gcesfa/gcesfa.hpp"
#include "esfa/interface/errors.hpp"

#include "rainfall/utility/helpers.hpp"
#include "SDL3/SDL.h"
static std::unordered_map<std::string, std::string> s_normalizedPathCache;
static std::mutex s_pathCacheMutex;

std::string rainfall::utils::normalizePathCasing(const std::string& path) {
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

namespace {
siphon::DiscInfo discInfo{};
esfa::interface::Registry swapRegistry;
std::string discLocation{};

char dvdRootPath[512] = ".";

struct DiscFile {
    SDL_IOStream*  iostream;
    size_t size;
};

std::string formatFromPath(const std::string& discPath) {
    std::string ext = std::filesystem::path(discPath).extension().string();
    if (!ext.empty() && ext.front() == '.') ext.erase(0, 1);
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    return ext;
}
}

namespace rainfall::dvd {

void setDiscLocation(const std::string& location) {
    discLocation = location;
    int err = siphon::discOpen(discLocation);

    if (err != 0) {
        throw std::runtime_error("Siphon returned an error during initialization: " + std::string(std::to_string(err)));
    }
}

GameId* getDiscId() {
    return &discInfo.game_id;
}

}

void log(void*, const char* msg) {
    RF_INFO("dvd", "%s", msg);
}

static std::string BuildDiscPath(const char* gamePath) {
    
    std::string p(gamePath);
    std::replace(p.begin(), p.end(), '\\', '/');

    size_t start = p.find_first_not_of('/');
    if (start == std::string::npos) return {};
    p.erase(0, start);

    return p;
}

extern "C" {

const char* DVDGetPathFromEntrynum(s32 entryNum) {
    if (entryNum >= 0 && entryNum < discInfo.entry_count) {
        return discInfo.entries[entryNum].name;
    }
    return nullptr;
}

void DVDInit() {
    if (discLocation.empty()) {
        throw std::runtime_error("Empty disc location during DVDInit. Call rainfall::dvd::setDiscLocation() with a valid disc location.");
    }

    int err = siphon_disc_inspect(NULL, &discInfo, NULL, NULL);

    if (err != 0) {
        throw std::runtime_error("Siphon returned an error during initialization: " + std::string(std::to_string(err)));
    }
}

BOOL DVDOpen(const char* fileName, DVDFileInfo* fileInfo) {
    if (!fileName || !fileInfo) return FALSE;

    std::string discPath = BuildDiscPath(fileName);
    if (discPath.empty()) return FALSE;
    RF_INFO("dvd", "DVDOpen(%s)", discPath.c_str());

    const std::string format = formatFromPath(fileName);

    void* data = nullptr;
    size_t size = 0;

    int err = siphon::discReadFile(discPath, &data, &size, NULL, NULL);
    if (err != 0 || !data) {
        RF_ERROR("dvd", "Siphon returned an error during DVDOpen: %s", err);
        free(data);
        return FALSE;
    }

    DiscFile* file = static_cast<DiscFile*>(malloc(sizeof(DiscFile)));
    if (!file) {
        free(data);
        return FALSE;
    }
    file->iostream = SDL_IOFromMem(data, size);
    file->size = size;

    if (!format.empty()) {
        try {
            gcesfa::InMemorySwap(swapRegistry, format, data, size);
        } catch (const esfa::UnknownFormatError&) {
            // No reader/writer for this extension (dol, ast, bin, ...).
        } catch (const std::exception& e) {
            RF_ERROR("dvd", "Swap failed for '%s': %s", discPath.c_str(), e.what());
            free(data);
            return FALSE;
        }
    }

    *fileInfo = {};
    fileInfo->startAddr = 0;
    fileInfo->length = static_cast<u32>(size);
    fileInfo->pcFileHandle = reinterpret_cast<FILE*>(file);

    return TRUE;
}

BOOL DVDClose(DVDFileInfo* fileInfo) {
    RF_INFO("dvd", "DVDClose()");
    if (fileInfo->pcFileHandle) {
        DiscFile* file = reinterpret_cast<DiscFile*>(fileInfo->pcFileHandle);
        SDL_CloseIO(file->iostream);
        free(file);
        fileInfo->pcFileHandle = NULL;
    }
    return TRUE;
}

s32 DVDReadPrio(DVDFileInfo* fileInfo, void* buffer, s32 length, s32 offset, s32 prio) {
    (void)prio;
    RF_INFO("dvd", "DVDReadPrio()");
    if (!fileInfo->pcFileHandle || !buffer || length < 0 || offset < 0) return -1;

    DiscFile* file = reinterpret_cast<DiscFile*>(fileInfo->pcFileHandle);
    if (static_cast<size_t>(offset) >= file->size) return 0;

    SDL_SeekIO(file->iostream, offset, SDL_IO_SEEK_SET);
    return SDL_ReadIO(file->iostream, buffer, length);
}

BOOL DVDReadAsyncPrio(DVDFileInfo* fileInfo, void* buffer, s32 length, s32 offset,
                      DVDCallback callback, s32 prio) {
    s32 result = DVDReadPrio(fileInfo, buffer, length, offset, prio);
    if (callback) {
        callback(result, fileInfo);
    }
    return result >= 0;
}

s32 DVDRead(DVDFileInfo* fileInfo, void* buffer, s32 length, s32 offset) {
    return DVDReadPrio(fileInfo, buffer, length, offset, 2);
}

s32 DVDConvertPathToEntrynum(const char* path) {
    if (!path) return -1;
    std::string discPath = BuildDiscPath(path);
    RF_INFO("dvd", "DVDConvertPathToEntrynum(%s)", discPath.c_str());

    for (int i = 0; i < discInfo.entry_count; i++) {
        //RF_INFO("dvd", "%s\n", discInfo.entries[i].name);
        if (strcasecmp(discInfo.entries[i].name, discPath.c_str()) == 0) {
            return i;
        }
    }


    return -1;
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
    memcpy(diskID.gameName, discInfo.game_id, 4);
    return &diskID;
}

BOOL DVDFastOpen(s32 entryNum, DVDFileInfo* fileInfo) {
    const char* path = DVDGetPathFromEntrynum(entryNum);
    if (!path) return FALSE;
    return DVDOpen(path, fileInfo);
}

s32 DVDGetFileInfoStatus(const DVDFileInfo* fileInfo) { return 0; }
BOOL DVDPrepareStreamAsync(DVDFileInfo* fileInfo, u32 length, u32 offset, DVDCallback callback) { return FALSE; }
s32 DVDGetTransferredSize(DVDFileInfo* fileInfo) { return 0; }
s32 DVDCancel(volatile DVDCommandBlock* block) { (void)block; return 0; }
struct DirListing {
    std::vector<std::pair<std::string, bool>> entries;
};

std::unordered_map<u32, DirListing> s_dirListings;
std::mutex s_dirMutex;
u32 s_nextDirHandle = 1;

BOOL DVDOpenDir(const char* dirName, DVDDir* dir) {
    return DVDFastOpenDir(DVDConvertPathToEntrynum(dirName), dir);
}

BOOL DVDFastOpenDir(s32 entryNum, DVDDir* dir) {
    RF_INFO("dvd", "DVDFastOpenDir()");
    if (dir == nullptr || entryNum >= 0 && entryNum < discInfo.entry_count) {
        RF_INFO("dvd", "DVDFastOpenDir is fucked");
        return FALSE;
    }

    
    GCEntry* entry = &discInfo.entries[entryNum];

    dir->entryNum = entryNum;
    dir->location = entry->discOffset;
    dir->next = 0;

    DirListing listing;
    for (int i = 0; i < entry->size; i++) {
        listing.entries.emplace_back(std::string_view(entry->name), entry->type == GC_ENTRY_DIR);
    }
    std::sort(listing.entries.begin(), listing.entries.end());

    std::lock_guard<std::mutex> lock(s_dirMutex);
    const u32 handle = s_nextDirHandle++;
    s_dirListings.emplace(handle, std::move(listing));
    dir->entryNum = handle;
    return TRUE;
}

int DVDReadDir(DVDDir* dir, DVDDirEntry* dirent) {
    RF_INFO("dvd", "DVDReadDir()");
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
    RF_INFO("dvd", "DVDCloseDir()");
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

const char* DVDGetRoot() {
    return dvdRootPath;
}

void DVDSetRoot(const char* rootPath) {
    strncpy(dvdRootPath, rootPath, sizeof(dvdRootPath) - 1);
    dvdRootPath[sizeof(dvdRootPath) - 1] = '\0';
}

BOOL DVDCheckDiskAsync(DVDCommandBlock* block, DVDCBCallback callback) {
    if (callback) {
        callback(0, block);
    }
    return TRUE;
}
}
