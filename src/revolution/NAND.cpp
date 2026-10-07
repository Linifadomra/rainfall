#include "revolution/nand.h"

#include "rainfall/mem/card.hpp"

#include <cstdio>
#include <cstring>

namespace card = rainfall::card;

namespace {
    constexpr s32 kMaxOpenFiles = 16;

    // NANDSeek whence values (SEEK_SET / SEEK_CUR / SEEK_END)
    constexpr s32 kSeekSet = 0;
    constexpr s32 kSeekCur = 1;
    constexpr s32 kSeekEnd = 2;

    struct OpenFile {
        bool used;
        int fileNo;
        card::File* file;
        u8 access;
        s32 pos;
    };

    OpenFile sFiles[kMaxOpenFiles];
    bool sInitialized = false;

    card::MemcardBackend& backend() {
        return card::GetBackend();
    }

    s32 toNandResult(const card::Result result) {
        switch (result) {
        case card::Result::Ok:
            return NAND_RESULT_OK;
        case card::Result::NoFile:
            return NAND_RESULT_NOEXISTS;
        case card::Result::FileExists:
            return NAND_RESULT_EXISTS;
        case card::Result::InvalidArgument:
        case card::Result::InvalidChannel:
        case card::Result::InvalidFile:
        case card::Result::InvalidOffset:
        case card::Result::Unsupported:
            return NAND_RESULT_INVALID;
        default:
            return NAND_RESULT_UNKNOWN;
        }
    }

    s32 ensureInitialized() {
        if (sInitialized) {
            return NAND_RESULT_OK;
        }

        backend().setPlatform(card::BackendPlatform::BACKEND_WII);
        const s32 result = toNandResult(backend().mount(0));
        if (result == NAND_RESULT_OK) {
            sInitialized = true;
        }
        return result;
    }

    OpenFile* lookup(const NANDFileInfo* pFileInfo) {
        if (pFileInfo == nullptr) {
            return nullptr;
        }

        const s32 idx = pFileInfo->fileDescriptor - 1;
        if (idx < 0 || idx >= kMaxOpenFiles || !sFiles[idx].used) {
            return nullptr;
        }
        return &sFiles[idx];
    }

    s32 allocSlot() {
        for (s32 i = 0; i < kMaxOpenFiles; i++) {
            if (!sFiles[i].used) {
                return i;
            }
        }
        return -1;
    }

    bool canRead(u8 access) {
        return access == NAND_ACCESS_READ || access == NAND_ACCESS_RW;
    }

    bool canWrite(u8 access) {
        return access == NAND_ACCESS_WRITE || access == NAND_ACCESS_RW;
    }

    s32 complete(s32 result, NANDCallback cb, NANDCommandBlock* block) {
        if (cb) {
            cb(result, block);
        }
        return NAND_RESULT_OK;
    }
}  // namespace

extern "C" {

void NANDSetUserData(NANDCommandBlock* block, void* data) {
    if (block) {
        block->userData = data;
    }
}

void* NANDGetUserData(const NANDCommandBlock* block) {
    return block ? block->userData : nullptr;
}

s32 NANDInit(void) {
    return ensureInitialized();
}

BOOL nandIsInitialized(void) {
    return sInitialized ? TRUE : FALSE;
}

s32 nandConvertErrorCode(const ISFSError) {
    return NAND_RESULT_UNKNOWN;
}

BOOL nandIsPrivatePath(const char*) {
    return FALSE;
}

void nandGenerateAbsPath(char* pOut, const char* pPath) {
    std::snprintf(pOut, NAND_MAX_PATH, "/%s", pPath ? pPath : "");
}

void nandGetParentDirectory(char* pOut, const char* pPath) {
    const char* slash = pPath ? std::strrchr(pPath, '/') : nullptr;
    if (slash == nullptr) {
        pOut[0] = '\0';
        return;
    }

    const auto len = static_cast< size_t >(slash - pPath);
    std::snprintf(pOut, NAND_MAX_PATH, "%.*s", static_cast< int >(len), pPath);
}

void nandGetRelativeName(char* pOut, const char* pPath) {
    const char* slash = pPath ? std::strrchr(pPath, '/') : nullptr;
    std::snprintf(pOut, NAND_MAX_PATH, "%s", slash ? slash + 1 : (pPath ? pPath : ""));
}

const char* nandGetHomeDir() {
    return "/";
}

s32 NANDGetHomeDir(char pPath[NAND_MAX_PATH]) {
    std::snprintf(pPath, NAND_MAX_PATH, "/");
    return NAND_RESULT_OK;
}

// lifecycle

s32 NANDCreate(const char* pPath, u8, u8) {
    s32 result = ensureInitialized();
    if (result != NAND_RESULT_OK) {
        return result;
    }
    if (pPath == nullptr) {
        return NAND_RESULT_INVALID;
    }

    // Created empty: NAND files grow as they are written
    card::File created;
    return toNandResult(backend().create(0, pPath, 0, created));
}

s32 NANDPrivateCreate(const char* pPath, u8 perm, u8 attr) {
    return NANDCreate(pPath, perm, attr);
}

s32 NANDPrivateCreateAsync(const char* pPath, u8 perm, u8 attr, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDCreate(pPath, perm, attr), cb, block);
}

s32 NANDPrivateCreateDirAsync(const char* pPath, u8, u8, NANDCallback cb, NANDCommandBlock* block) {
    s32 result = ensureInitialized();
    if (result == NAND_RESULT_OK) {
        result = pPath ? toNandResult(backend().createDirectory(pPath)) : NAND_RESULT_INVALID;
    }
    return complete(result, cb, block);
}

s32 NANDOpen(const char* pPath, NANDFileInfo* pFileInfo, u8 accessType) {
    if (pPath == nullptr || pFileInfo == nullptr) {
        return NAND_RESULT_INVALID;
    }

    s32 result = ensureInitialized();
    if (result != NAND_RESULT_OK) {
        return result;
    }

    const s32 slot = allocSlot();
    if (slot < 0) {
        return NAND_RESULT_ALLOC_FAILED;
    }

    const int fileNo = card::AllocateFileSlot();
    if (fileNo < 0) {
        return NAND_RESULT_ALLOC_FAILED;
    }

    card::File* file = card::GetFile(fileNo);
    const card::Result openResult = backend().open(0, pPath, *file);
    if (openResult != card::Result::Ok) {
        card::FreeFileSlot(fileNo);
        return toNandResult(openResult);
    }

    OpenFile& entry = sFiles[slot];
    entry.used = true;
    entry.fileNo = fileNo;
    entry.file = file;
    entry.access = accessType;
    entry.pos = 0;

    std::memset(pFileInfo, 0, sizeof(NANDFileInfo));
    pFileInfo->fileDescriptor = slot + 1;
    pFileInfo->accType = accessType;
    std::snprintf(pFileInfo->origPath, NAND_MAX_PATH, "%s", pPath);

    return NAND_RESULT_OK;
}

s32 NANDPrivateOpen(const char* pPath, NANDFileInfo* pFileInfo, u8 accessType) {
    return NANDOpen(pPath, pFileInfo, accessType);
}

s32 NANDOpenAsync(const char* pPath, NANDFileInfo* pFileInfo, u8 accessType, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDOpen(pPath, pFileInfo, accessType), cb, block);
}

s32 NANDPrivateOpenAsync(const char* pPath, NANDFileInfo* pFileInfo, const u8 accessType, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDOpen(pPath, pFileInfo, accessType), cb, block);
}

s32 NANDSafeOpenAsync(const char* pPath, NANDFileInfo* pFileInfo, u8 accessType, void*, u32, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDOpen(pPath, pFileInfo, accessType), cb, block);
}

s32 NANDPrivateSafeOpenAsync(const char* pPath, NANDFileInfo* pFileInfo, const u8 accessType, void*, const u32, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDOpen(pPath, pFileInfo, accessType), cb, block);
}

s32 NANDClose(NANDFileInfo* pFileInfo) {
    OpenFile* entry = lookup(pFileInfo);
    if (entry == nullptr) {
        return NAND_RESULT_INVALID;
    }

    const card::Result result = backend().close(*entry->file);
    card::FreeFileSlot(entry->fileNo);

    entry->used = false;
    entry->file = nullptr;
    pFileInfo->fileDescriptor = 0;
    pFileInfo->origFd = 0;

    return toNandResult(result);
}

s32 NANDSafeClose(NANDFileInfo* pFileInfo) {
    return NANDClose(pFileInfo);
}

s32 NANDCloseAsync(NANDFileInfo* pFileInfo, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDClose(pFileInfo), cb, block);
}

s32 NANDSafeCloseAsync(NANDFileInfo* pFileInfo, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDClose(pFileInfo), cb, block);
}

// operations

s32 NANDRead(NANDFileInfo* pFileInfo, void* pBuffer, u32 length) {
    OpenFile* entry = lookup(pFileInfo);
    if (entry == nullptr || pBuffer == nullptr) {
        return NAND_RESULT_INVALID;
    }
    if (!canRead(entry->access)) {
        return NAND_RESULT_ACCESS;
    }

    // NAND reads return the number of bytes actually read, so we clamp at EOF
    s32 count = static_cast< s32 >(length);

    if (const s32 remaining = static_cast< s32 >(entry->file->size) - entry->pos; count > remaining) {
        count = remaining;
    }

    if (count <= 0) {
        return 0;
    }

    const card::Result result = backend().read(*entry->file, pBuffer, static_cast< size_t >(count), static_cast< size_t >(entry->pos));
    if (result != card::Result::Ok) {
        return toNandResult(result);
    }

    entry->pos += count;
    return count;
}

s32 NANDReadAsync(NANDFileInfo* pFileInfo, void* pBuffer, u32 length, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDRead(pFileInfo, pBuffer, length), cb, block);
}

s32 NANDWrite(NANDFileInfo* pFileInfo, const void* pBuffer, u32 length) {
    OpenFile* entry = lookup(pFileInfo);
    if (entry == nullptr || (pBuffer == nullptr && length != 0)) {
        return NAND_RESULT_INVALID;
    }
    if (!canWrite(entry->access)) {
        return NAND_RESULT_ACCESS;
    }
    if (length == 0) {
        return 0;
    }

    // Files grow as needed in Wii mode
    const card::Result result = backend().write(*entry->file, pBuffer, length, static_cast< size_t >(entry->pos));
    if (result != card::Result::Ok) {
        return toNandResult(result);
    }

    entry->pos += static_cast< s32 >(length);
    return static_cast< s32 >(length);
}

s32 NANDWriteAsync(NANDFileInfo* pFileInfo, const void* pBuffer, u32 length, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDWrite(pFileInfo, pBuffer, length), cb, block);
}

s32 NANDSeek(NANDFileInfo* pFileInfo, s32 offset, s32 whence) {
    OpenFile* entry = lookup(pFileInfo);
    if (entry == nullptr) {
        return NAND_RESULT_INVALID;
    }

    const s32 length = static_cast< s32 >(entry->file->size);

    s32 base;
    switch (whence) {
    case kSeekSet:
        base = 0;
        break;
    case kSeekCur:
        base = entry->pos;
        break;
    case kSeekEnd:
        base = length;
        break;
    default:
        return NAND_RESULT_INVALID;
    }

    const s32 newPos = base + offset;
    if (newPos < 0 || newPos > length) {
        return NAND_RESULT_INVALID;
    }

    entry->pos = newPos;
    return newPos;
}

s32 NANDSeekAsync(NANDFileInfo* pFileInfo, s32 offset, s32 whence, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDSeek(pFileInfo, offset, whence), cb, block);
}

s32 NANDGetLength(NANDFileInfo* pFileInfo, u32* pLength) {
    OpenFile* entry = lookup(pFileInfo);
    if (entry == nullptr || pLength == nullptr) {
        return NAND_RESULT_INVALID;
    }

    *pLength = static_cast< u32 >(entry->file->size);
    return NAND_RESULT_OK;
}

s32 NANDGetLengthAsync(NANDFileInfo* pFileInfo, u32* pLength, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDGetLength(pFileInfo, pLength), cb, block);
}

s32 NANDDelete(const char* pPath) {
    const s32 init = ensureInitialized();
    if (init != NAND_RESULT_OK) {
        return init;
    }
    if (pPath == nullptr) {
        return NAND_RESULT_INVALID;
    }

    return toNandResult(backend().remove(0, pPath));
}

s32 NANDPrivateDelete(const char* pPath) {
    return NANDDelete(pPath);
}

s32 NANDPrivateDeleteAsync(const char* pPath, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDDelete(pPath), cb, block);
}

s32 NANDMove(const char* pSrc, const char* pDst) {
    const s32 init = ensureInitialized();
    if (init != NAND_RESULT_OK) {
        return init;
    }
    if (pSrc == nullptr || pDst == nullptr) {
        return NAND_RESULT_INVALID;
    }

    return toNandResult(backend().rename(pSrc, pDst));
}

s32 NANDCheck(u32, u32, u32* pAnswer) {
    if (pAnswer != nullptr) {
        *pAnswer = 0;
    }
    return NAND_RESULT_OK;
}

s32 NANDGetStatus(const char* pPath, NANDStatus* pStatus) {
    if (pPath == nullptr || pStatus == nullptr) {
        return NAND_RESULT_INVALID;
    }

    const s32 init = ensureInitialized();
    if (init != NAND_RESULT_OK) {
        return init;
    }

    bool isDirectory = false;
    const card::Result result = backend().query(pPath, isDirectory);
    if (result != card::Result::Ok) {
        return toNandResult(result);
    }

    std::memset(pStatus, 0, sizeof(NANDStatus));
    pStatus->permission = static_cast< u8 >(NAND_PERM_RWALL);
    return NAND_RESULT_OK;
}

s32 NANDPrivateGetStatus(const char* pPath, NANDStatus* pStatus) {
    return NANDGetStatus(pPath, pStatus);
}

s32 NANDPrivateGetStatusAsync(const char* pPath, NANDStatus* pStatus, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDGetStatus(pPath, pStatus), cb, block);
}

s32 NANDPrivateGetTypeAsync(const char* pPath, u8* pType, NANDCallback cb, NANDCommandBlock* block) {
    s32 result = NAND_RESULT_INVALID;

    if (pPath != nullptr && pType != nullptr && ensureInitialized() == NAND_RESULT_OK) {
        bool isDirectory = false;
        result = toNandResult(backend().query(pPath, isDirectory));
        if (result == NAND_RESULT_OK) {
            *pType = isDirectory ? 2 : 1;  // 1 = file, 2 = directory
        }
    }

    return complete(result, cb, block);
}

s32 NANDSecretGetUsage(const char*, u32* a, u32* b) {
    if (a) {
        *a = 0;
    }
    if (b) {
        *b = 0;
    }
    return NAND_RESULT_OK;
}

void NANDInitBanner(NANDBanner* banner, u32 flag, const u16*, const u16*) {
    if (banner) {
        std::memset(banner, 0, sizeof(NANDBanner));
        banner->signature = NAND_BANNER_SIGNATURE;
        banner->flag = flag;
    }
}

}  // extern "C"
