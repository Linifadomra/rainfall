#include "revolution/arc.h"
#include "revolution/os.h"
#include <cctype>
#include <cstring>

namespace {
    struct FSTEntry {
        u32 isDirAndStringOff;
        u32 parentOrPosition;
        u32 nextEntryOrLength;
    };

    bool entryIsDir(const FSTEntry* fstStart, u32 i) {
        return (fstStart[i].isDirAndStringOff & 0xFF000000) != 0;
    }

    u32 stringOff(const FSTEntry* fstStart, u32 i) {
        return fstStart[i].isDirAndStringOff & 0x00FFFFFF;
    }

    u32 parentDir(const FSTEntry* fstStart, u32 i) {
        return fstStart[i].parentOrPosition;
    }

    u32 nextDir(const FSTEntry* fstStart, u32 i) {
        return fstStart[i].nextEntryOrLength;
    }

    u32 filePosition(const FSTEntry* fstStart, u32 i) {
        return fstStart[i].parentOrPosition;
    }

    u32 fileLength(const FSTEntry* fstStart, u32 i) {
        return fstStart[i].nextEntryOrLength;
    }

    bool isSame(const char* path, const char* string) {
        while (*string != '\0') {
            if (tolower(static_cast< unsigned char >(*path++)) != tolower(static_cast< unsigned char >(*string++))) {
                return false;
            }
        }

        return *path == '/' || *path == '\0';
    }

    u32 myStrncpy(char* dest, const char* src, u32 maxlen) {
        u32 i = maxlen;

        while (i > 0 && *src != 0) {
            *dest++ = *src++;
            i--;
        }

        return maxlen - i;
    }

    u32 entryToPath(ARCHandle* handle, u32 entry, char* path, u32 maxlen) {
        const FSTEntry* FSTEntries = static_cast< const FSTEntry* >(handle->FSTStart);

        if (entry == 0) {
            return 0;
        }

        const char* name = handle->FSTStringStart + stringOff(FSTEntries, entry);
        u32 loc = entryToPath(handle, parentDir(FSTEntries, entry), path, maxlen);

        if (loc == maxlen) {
            return loc;
        }

        path[loc++] = '/';
        loc += myStrncpy(path + loc, name, maxlen - loc);
        return loc;
    }

    bool ARCConvertEntrynumToPath(ARCHandle* handle, s32 entrynum, char* path, u32 maxlen) {
        const FSTEntry* FSTEntries = static_cast< const FSTEntry* >(handle->FSTStart);

        u32 loc = entryToPath(handle, static_cast< u32 >(entrynum), path, maxlen);

        if (loc == maxlen) {
            path[maxlen - 1] = '\0';
            return false;
        }

        if (entryIsDir(FSTEntries, entrynum)) {
            if (loc == maxlen - 1) {
                path[loc] = '\0';
                return false;
            }

            path[loc++] = '/';
        }

        path[loc] = '\0';
        return true;
    }
}  // namespace

BOOL ARCInitHandle(void* arcStart, ARCHandle* handle) {
    const ARCHeader* arcHeader = static_cast< const ARCHeader* >(arcStart);

    if (arcHeader->magic != 0x55AA382D) {
        OSPanic(__FILE__, __LINE__, "ARCInitHandle: bad archive format");
    }

    const FSTEntry* FSTEntries = reinterpret_cast< const FSTEntry* >(static_cast< const u8* >(arcStart) + arcHeader->fstStart);

    handle->archiveStartAddr = arcStart;
    handle->FSTStart = const_cast< FSTEntry* >(FSTEntries);
    handle->fileStart = const_cast< u8* >(static_cast< const u8* >(arcStart) + arcHeader->fileStart);
    handle->entryNum = nextDir(FSTEntries, 0);
    handle->FSTStringStart = const_cast< char* >(reinterpret_cast< const char* >(&FSTEntries[handle->entryNum]));
    handle->FSTLength = static_cast< u32 >(arcHeader->fstSize);
    handle->currDir = 0;
    return TRUE;
}

s32 ARCConvertPathToEntrynum(ARCHandle* handle, const char* pathPtr) {
    u32 dirLookAt = handle->currDir;
    const FSTEntry* FSTEntries = static_cast< const FSTEntry* >(handle->FSTStart);

    while (true) {
        if (*pathPtr == '\0') {
            return static_cast< s32 >(dirLookAt);
        } else if (*pathPtr == '/') {
            dirLookAt = 0;
            pathPtr++;
            continue;
        } else if (*pathPtr == '.') {
            if (*(pathPtr + 1) == '.') {
                if (*(pathPtr + 2) == '/') {
                    dirLookAt = parentDir(FSTEntries, dirLookAt);
                    pathPtr += 3;
                    continue;
                } else if (*(pathPtr + 2) == '\0') {
                    return static_cast< s32 >(parentDir(FSTEntries, dirLookAt));
                }
            } else if (*(pathPtr + 1) == '/') {
                pathPtr += 2;
                continue;
            } else if (*(pathPtr + 1) == '\0') {
                return static_cast< s32 >(dirLookAt);
            }
        }

        const char* ptr;
        for (ptr = pathPtr; *ptr != '\0' && *ptr != '/'; ptr++) {
        }

        bool isDir = *ptr != '\0';
        s32 length = static_cast< s32 >(ptr - pathPtr);
        ptr = pathPtr;

        u32 i = dirLookAt + 1;
        bool found = false;

        while (i < nextDir(FSTEntries, dirLookAt)) {
            if (!entryIsDir(FSTEntries, i) && isDir) {
                i++;
                continue;
            }

            const char* stringPtr = handle->FSTStringStart + stringOff(FSTEntries, i);

            if (*stringPtr == '.' && *(stringPtr + 1) == '\0') {
                i++;
                continue;
            }

            if (isSame(ptr, stringPtr)) {
                found = true;
                break;
            }

            i = entryIsDir(FSTEntries, i) ? nextDir(FSTEntries, i) : i + 1;
        }

        if (!found) {
            return -1;
        }

        if (!isDir) {
            return static_cast< s32 >(i);
        }

        dirLookAt = i;
        pathPtr += length + 1;
    }
}

BOOL ARCOpen(ARCHandle* handle, const char* fileName, ARCFileInfo* af) {
    const FSTEntry* FSTEntries = static_cast< const FSTEntry* >(handle->FSTStart);
    s32 entry = ARCConvertPathToEntrynum(handle, fileName);

    if (entry < 0) {
        char currentDir[128];
        ARCGetCurrentDir(handle, currentDir, 128);
        OSReport("Warning: ARCOpen(): file '%s' was not found under %s in the archive.\n", fileName, currentDir);
        return FALSE;
    }

    if (entryIsDir(FSTEntries, entry)) {
        return FALSE;
    }

    af->handle = handle;
    af->startOffset = filePosition(FSTEntries, entry);
    af->length = fileLength(FSTEntries, entry);
    return TRUE;
}

BOOL ARCFastOpen(ARCHandle* handle, s32 entrynum, ARCFileInfo* af) {
    const FSTEntry* FSTEntries = static_cast< const FSTEntry* >(handle->FSTStart);

    if (entrynum < 0 || static_cast< u32 >(entrynum) >= handle->entryNum || entryIsDir(FSTEntries, entrynum)) {
        return FALSE;
    }

    af->handle = handle;
    af->startOffset = filePosition(FSTEntries, entrynum);
    af->length = fileLength(FSTEntries, entrynum);
    return TRUE;
}

void* ARCGetStartAddrInMem(ARCFileInfo* af) {
    ARCHandle* handle = af->handle;
    return static_cast< u8* >(handle->archiveStartAddr) + af->startOffset;
}

u32 ARCGetLength(ARCFileInfo* af) {
    return af->length;
}

BOOL ARCClose(ARCFileInfo*) {
    return TRUE;
}

BOOL ARCChangeDir(ARCHandle* handle, const char* dirName) {
    s32 entry = ARCConvertPathToEntrynum(handle, dirName);
    const FSTEntry* FSTEntries = static_cast< const FSTEntry* >(handle->FSTStart);

    if (entry < 0 || !entryIsDir(FSTEntries, entry)) {
        return FALSE;
    }

    handle->currDir = static_cast< u32 >(entry);
    return TRUE;
}

BOOL ARCGetCurrentDir(ARCHandle* handle, char* path, u32 maxlen) {
    return ARCConvertEntrynumToPath(handle, static_cast< s32 >(handle->currDir), path, maxlen);
}

BOOL ARCOpenDir(ARCHandle* handle, const char* dirName, ARCDir* dir) {
    s32 entry = ARCConvertPathToEntrynum(handle, dirName);
    const FSTEntry* FSTEntries = static_cast< const FSTEntry* >(handle->FSTStart);

    if (entry < 0 || !entryIsDir(FSTEntries, entry)) {
        return FALSE;
    }

    dir->handle = handle;
    dir->entryNum = static_cast< u32 >(entry);
    dir->location = static_cast< u32 >(entry) + 1;
    dir->next = nextDir(FSTEntries, entry);
    return TRUE;
}

BOOL ARCReadDir(ARCDir* dir, ARCDirEntry* dirent) {
    const FSTEntry* FSTEntries = static_cast< const FSTEntry* >(dir->handle->FSTStart);
    ARCHandle* handle = dir->handle;
    u32 loc = dir->location;

    while (true) {
        if (loc <= dir->entryNum || dir->next <= loc) {
            return FALSE;
        }

        dirent->handle = handle;
        dirent->entryNum = loc;
        dirent->isDir = entryIsDir(FSTEntries, loc);
        dirent->name = handle->FSTStringStart + stringOff(FSTEntries, loc);

        if (dirent->name[0] == '.' && dirent->name[1] == '\0') {
            loc++;
            continue;
        }

        dir->location = entryIsDir(FSTEntries, loc) ? nextDir(FSTEntries, loc) : loc + 1;
        return TRUE;
    }
}

BOOL ARCCloseDir(ARCDir*) {
    return TRUE;
}
