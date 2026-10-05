#include "revolution/nand.h"

#include <dolphin/card.h>

#include <cstdio>
#include <cstring>

namespace {
    constexpr s32 kChan = 0;
    constexpr s32 kMaxOpenFiles = 16;
    constexpr s32 kDefaultCreateSize = 0x10000;

    // NANDSeek whence values (SEEK_SET / SEEK_CUR / SEEK_END)
    constexpr s32 kSeekSet = 0;
    constexpr s32 kSeekCur = 1;
    constexpr s32 kSeekEnd = 2;

    struct OpenFile {
        bool used;
        CARDFileInfo info;
        s32 pos;
    };

    OpenFile sFiles[kMaxOpenFiles];
    alignas(32) u8 sWorkArea[CARD_WORKAREA_SIZE];
    bool sMounted = false;

    s32 toNandResult(s32 cardResult) {
        switch (cardResult) {
        case CARD_RESULT_READY:
            return NAND_RESULT_OK;
        case CARD_RESULT_NOFILE:
            return NAND_RESULT_NOEXISTS;
        case CARD_RESULT_EXIST:
            return NAND_RESULT_EXISTS;
        case CARD_RESULT_INSSPACE:
        case CARD_RESULT_NOENT:
            return NAND_RESULT_ALLOC_FAILED;
        case CARD_RESULT_NOPERM:
            return NAND_RESULT_ACCESS;
        case CARD_RESULT_NAMETOOLONG:
            return NAND_RESULT_INVALID;
        default:
            return NAND_RESULT_UNKNOWN;
        }
    }

    s32 ensureMounted() {
        if (sMounted) {
            return CARD_RESULT_READY;
        }

        CARDInit();
        s32 result = CARDMount(kChan, sWorkArea, nullptr);
        if (result == CARD_RESULT_BROKEN) {
            result = CARDCheck(kChan);
        }
        if (result == CARD_RESULT_ENCODING) {
            result = CARD_RESULT_READY;
        }

        if (result == CARD_RESULT_READY) {
            sMounted = true;
        }
        return result;
    }

    // Reduces to a flat name (for interop with CARD)
    bool toCardName(const char* pPath, char (&out)[CARD_FILENAME_MAX + 1]) {
        if (pPath == nullptr) {
            return false;
        }

        const char* base = pPath;
        for (const char* p = pPath; *p != '\0'; ++p) {
            if (*p == '/' || *p == '\\') {
                base = p + 1;
            }
        }

        const size_t len = std::strlen(base);
        if (len == 0 || len > CARD_FILENAME_MAX) {
            return false;
        }

        std::memcpy(out, base, len + 1);
        return true;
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

    s32 cardExists(const char* pName) {
        CARDFileInfo info;
        const s32 result = CARDOpen(kChan, pName, &info);
        if (result == CARD_RESULT_READY) {
            CARDClose(&info);
        }
        return result;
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
    return toNandResult(ensureMounted());
}

BOOL nandIsInitialized(void) {
    return sMounted ? TRUE : FALSE;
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

    const size_t len = static_cast< size_t >(slash - pPath);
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
    s32 result = ensureMounted();
    if (result != CARD_RESULT_READY) {
        return toNandResult(result);
    }

    char name[CARD_FILENAME_MAX + 1];
    if (!toCardName(pPath, name)) {
        return NAND_RESULT_INVALID;
    }

    CARDFileInfo info;
    result = CARDCreate(kChan, name, kDefaultCreateSize, &info);
    if (result == CARD_RESULT_READY) {
        CARDClose(&info);
    }
    return toNandResult(result);
}

s32 NANDPrivateCreate(const char* pPath, u8 perm, u8 attr) {
    return NANDCreate(pPath, perm, attr);
}

s32 NANDPrivateCreateAsync(const char* pPath, u8 perm, u8 attr, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDCreate(pPath, perm, attr), cb, block);
}

s32 NANDPrivateCreateDirAsync(const char*, u8, u8, NANDCallback cb, NANDCommandBlock* block) {
    // CARD has no directories
    return complete(NAND_RESULT_OK, cb, block);
}

s32 NANDOpen(const char* pPath, NANDFileInfo* pFileInfo, u8 accessType) {
    if (pFileInfo == nullptr) {
        return NAND_RESULT_INVALID;
    }

    s32 result = ensureMounted();
    if (result != CARD_RESULT_READY) {
        return toNandResult(result);
    }

    char name[CARD_FILENAME_MAX + 1];
    if (!toCardName(pPath, name)) {
        return NAND_RESULT_INVALID;
    }

    const s32 slot = allocSlot();
    if (slot < 0) {
        return NAND_RESULT_ALLOC_FAILED;
    }

    OpenFile& file = sFiles[slot];
    result = CARDOpen(kChan, name, &file.info);

    // Opening for write creates the file
    const bool wantsWrite = accessType == NAND_ACCESS_WRITE || accessType == NAND_ACCESS_RW;
    if (result == CARD_RESULT_NOFILE && wantsWrite) {
        CARDFileInfo created;
        result = CARDCreate(kChan, name, kDefaultCreateSize, &created);
        if (result == CARD_RESULT_READY) {
            CARDClose(&created);
            result = CARDOpen(kChan, name, &file.info);
        }
    }

    if (result != CARD_RESULT_READY) {
        return toNandResult(result);
    }

    file.used = true;
    file.pos = 0;

    std::memset(pFileInfo, 0, sizeof(NANDFileInfo));
    pFileInfo->fileDescriptor = slot + 1;
    pFileInfo->accType = accessType;
    std::snprintf(pFileInfo->origPath, NAND_MAX_PATH, "%s", pPath ? pPath : "");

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
    OpenFile* file = lookup(pFileInfo);
    if (file == nullptr) {
        return NAND_RESULT_INVALID;
    }

    const s32 result = CARDClose(&file->info);
    file->used = false;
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
    OpenFile* file = lookup(pFileInfo);
    if (file == nullptr || pBuffer == nullptr) {
        return NAND_RESULT_INVALID;
    }

    // NAND reads return the number of bytes actually read, so we clamp at EOF
    s32 count = static_cast< s32 >(length);
    const s32 remaining = file->info.length - file->pos;
    if (count > remaining) {
        count = remaining;
    }
    if (count <= 0) {
        return 0;
    }

    const s32 result = CARDRead(&file->info, pBuffer, count, file->pos);
    if (result != CARD_RESULT_READY) {
        return toNandResult(result);
    }

    file->pos += count;
    return count;
}

s32 NANDReadAsync(NANDFileInfo* pFileInfo, void* pBuffer, u32 length, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDRead(pFileInfo, pBuffer, length), cb, block);
}

s32 NANDWrite(NANDFileInfo* pFileInfo, const void* pBuffer, u32 length) {
    OpenFile* file = lookup(pFileInfo);
    if (file == nullptr || pBuffer == nullptr) {
        return NAND_RESULT_INVALID;
    }

    const s32 count = static_cast< s32 >(length);

    // TODO: CARD files cannot grow past their create-time size, maybe an issue?
    if (file->pos + count > file->info.length) {
        return NAND_RESULT_ALLOC_FAILED;
    }
    if (count == 0) {
        return 0;
    }

    const s32 result = CARDWrite(&file->info, pBuffer, count, file->pos);
    if (result != CARD_RESULT_READY) {
        return toNandResult(result);
    }

    file->pos += count;
    return count;
}

s32 NANDWriteAsync(NANDFileInfo* pFileInfo, const void* pBuffer, u32 length, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDWrite(pFileInfo, pBuffer, length), cb, block);
}

s32 NANDSeek(NANDFileInfo* pFileInfo, s32 offset, s32 whence) {
    OpenFile* file = lookup(pFileInfo);
    if (file == nullptr) {
        return NAND_RESULT_INVALID;
    }

    s32 base;
    switch (whence) {
    case kSeekSet:
        base = 0;
        break;
    case kSeekCur:
        base = file->pos;
        break;
    case kSeekEnd:
        base = file->info.length;
        break;
    default:
        return NAND_RESULT_INVALID;
    }

    const s32 newPos = base + offset;
    if (newPos < 0 || newPos > file->info.length) {
        return NAND_RESULT_INVALID;
    }

    file->pos = newPos;
    return newPos;
}

s32 NANDSeekAsync(NANDFileInfo* pFileInfo, s32 offset, s32 whence, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDSeek(pFileInfo, offset, whence), cb, block);
}

s32 NANDGetLength(NANDFileInfo* pFileInfo, u32* pLength) {
    OpenFile* file = lookup(pFileInfo);
    if (file == nullptr || pLength == nullptr) {
        return NAND_RESULT_INVALID;
    }

    *pLength = static_cast< u32 >(file->info.length);
    return NAND_RESULT_OK;
}

s32 NANDGetLengthAsync(NANDFileInfo* pFileInfo, u32* pLength, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDGetLength(pFileInfo, pLength), cb, block);
}

s32 NANDDelete(const char* pPath) {
    s32 result = ensureMounted();
    if (result != CARD_RESULT_READY) {
        return toNandResult(result);
    }

    char name[CARD_FILENAME_MAX + 1];
    if (!toCardName(pPath, name)) {
        return NAND_RESULT_INVALID;
    }

    return toNandResult(CARDDelete(kChan, name));
}

s32 NANDPrivateDelete(const char* pPath) {
    return NANDDelete(pPath);
}

s32 NANDPrivateDeleteAsync(const char* pPath, NANDCallback cb, NANDCommandBlock* block) {
    return complete(NANDDelete(pPath), cb, block);
}

s32 NANDMove(const char* pSrc, const char* pDst) {
    // no need to actually move, CARD is flat
    s32 result = ensureMounted();
    if (result != CARD_RESULT_READY) {
        return toNandResult(result);
    }

    char name[CARD_FILENAME_MAX + 1];
    if (!toCardName(pSrc, name) || pDst == nullptr) {
        return NAND_RESULT_INVALID;
    }

    return toNandResult(cardExists(name));
}

s32 NANDCheck(u32, u32, u32* pAnswer) {
    // CARDCreate reports insufficient space itself, no need to pre-fail
    if (pAnswer != nullptr) {
        *pAnswer = 0;
    }
    return NAND_RESULT_OK;
}

s32 NANDGetStatus(const char* pPath, NANDStatus* pStatus) {
    if (pStatus == nullptr) {
        return NAND_RESULT_INVALID;
    }

    s32 result = ensureMounted();
    if (result != CARD_RESULT_READY) {
        return toNandResult(result);
    }

    char name[CARD_FILENAME_MAX + 1];
    if (!toCardName(pPath, name)) {
        return NAND_RESULT_INVALID;
    }

    result = cardExists(name);
    if (result != CARD_RESULT_READY) {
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

    char name[CARD_FILENAME_MAX + 1];
    if (pType != nullptr && toCardName(pPath, name) && ensureMounted() == CARD_RESULT_READY) {
        result = toNandResult(cardExists(name));
        if (result == NAND_RESULT_OK) {
            *pType = 1; // file (2 would be a directory)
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
