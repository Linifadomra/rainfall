#include <algorithm>
#include <mutex>
#include <stdexcept>
#include <string.h>
#include <string>
#include <unordered_map>
#include <filesystem>

#include "dolphin/dvd.h"
#include "dolphin/gx/GXPriv.h"
#include "dolphin/types.h"

#include "rainfall/log.h"
#include "rainfall/dvd.hpp"
#include "siphon.hpp"

#include "gcesfa/gcesfa.hpp"
#include "esfa/interface/errors.hpp"

namespace {
siphon::DiscInfo discInfo{};
esfa::interface::Registry swapRegistry;
std::string discLocation{};

char* dvdPathTable[4096] = { nullptr };
int dvdEntryCount = 0;

struct DiscFile {
    void*  data;
    size_t size;
};

const char* getPathFromEntryNum(s32 entryNum) {
    if (entryNum >= 0 && entryNum < dvdEntryCount) {
        return dvdPathTable[entryNum];
    }
    return nullptr;
}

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
}

GameId* getDiscId() {
    return &discInfo.game_id;
}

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

void DVDInit() {
    if (discLocation.empty()) {
        throw std::runtime_error("Empty disc location during DVDInit. Call rainfall::dvd::setDiscLocation() with a valid disc location.");
    }

    int err = siphon::discInspect(discLocation, discInfo);

    if (err != 0) {
        throw std::runtime_error("Siphon returned an error during initialization: " + std::string(std::to_string(err)));
    }
}

BOOL DVDOpen(const char* fileName, DVDFileInfo* fileInfo) {
    if (!fileName || !fileInfo) return FALSE;

    std::string discPath = BuildDiscPath(fileName);
    if (discPath.empty()) return FALSE;

    const std::string format = formatFromPath(fileName);

    void* data = nullptr;
    size_t size = 0;

    int err = siphon::discReadFile(discLocation, discPath, &data, &size);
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
    file->data = data;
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
    if (fileInfo->pcFileHandle) {
        DiscFile* file = reinterpret_cast<DiscFile*>(fileInfo->pcFileHandle);
        free(file->data);
        free(file);
        fileInfo->pcFileHandle = NULL;
    }
    return TRUE;
}

s32 DVDReadPrio(DVDFileInfo* fileInfo, void* buffer, s32 length, s32 offset, s32 prio) {
    (void)prio;
    if (!fileInfo->pcFileHandle || !buffer || length < 0 || offset < 0) return -1;

    DiscFile* file = reinterpret_cast<DiscFile*>(fileInfo->pcFileHandle);
    if (static_cast<size_t>(offset) >= file->size) return 0;

    size_t toRead = std::min(static_cast<size_t>(length), file->size - static_cast<size_t>(offset));
    memcpy(buffer, static_cast<const u8*>(file->data) + offset, toRead);

    return static_cast<s32>(toRead);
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

    for (int i = 0; i < dvdEntryCount; i++) {
        if (dvdPathTable[i] && strcmp(dvdPathTable[i], path) == 0) {
            return i;
        }
    }

    if (dvdEntryCount < 4096) {
        int entryNum = dvdEntryCount++;
        dvdPathTable[entryNum] = strdup(path);
        return entryNum;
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
    return &diskID;
}

BOOL DVDFastOpen(s32 entrynum, DVDFileInfo* fileInfo) {
    const char* path = getPathFromEntryNum(entrynum);
    if (!path) return FALSE;
    return DVDOpen(path, fileInfo);
}

s32 DVDGetFileInfoStatus(const DVDFileInfo* fileInfo) { return 0; }
BOOL DVDPrepareStreamAsync(DVDFileInfo* fileInfo, u32 length, u32 offset, DVDCallback callback) { return FALSE; }
s32 DVDGetTransferredSize(DVDFileInfo* fileInfo) { return 0; }
s32 DVDCancel(volatile DVDCommandBlock* block) { (void)block; return 0; }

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

void DVDSetRoot(const char* rootPath) {
    (void)rootPath;
}

}
