#include "revolution/nand.h"
#include <cstring>

extern "C" {

void NANDSetUserData(NANDCommandBlock* block, void* data) {
    if (block) {
        block->userData = data;
    }
}

void* NANDGetUserData(const NANDCommandBlock* block) {
    return block ? block->userData : nullptr;
}

ATTRIBUTE_WEAK s32 NANDInit(void) {
    return NAND_RESULT_OK;
}

ATTRIBUTE_WEAK BOOL nandIsInitialized(void) {
    return TRUE;
}

ATTRIBUTE_WEAK s32 NANDCreate(const char*, u8, u8) {
    return NAND_RESULT_OK;
}

s32 NANDPrivateCreate(const char*, u8, u8) {
    return NAND_RESULT_OK;
}

s32 NANDPrivateCreateAsync(const char*, u8, u8, NANDCallback cb, NANDCommandBlock* block) {
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

ATTRIBUTE_WEAK s32 NANDOpen(const char*, NANDFileInfo* info, u8) {
    if (info) {
        info->fileDescriptor = 1;
    }
    return NAND_RESULT_OK;
}

s32 NANDPrivateOpen(const char*, NANDFileInfo* info, u8) {
    if (info) {
        info->fileDescriptor = 1;
    }
    return NAND_RESULT_OK;
}

s32 NANDOpenAsync(const char*, NANDFileInfo* info, u8, NANDCallback cb, NANDCommandBlock* block) {
    if (info) {
        info->fileDescriptor = 1;
    }
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

s32 NANDPrivateOpenAsync(const char*, NANDFileInfo* info, const u8, NANDCallback cb, NANDCommandBlock* block) {
    if (info) {
        info->fileDescriptor = 1;
    }
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

s32 NANDSafeOpenAsync(const char*, NANDFileInfo* info, u8, void*, u32, NANDCallback cb, NANDCommandBlock* block) {
    if (info) {
        info->fileDescriptor = 1;
    }
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

s32 NANDPrivateSafeOpenAsync(const char*, NANDFileInfo* info, const u8, void*, const u32, NANDCallback cb, NANDCommandBlock* block) {
    if (info) {
        info->fileDescriptor = 1;
    }
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

ATTRIBUTE_WEAK s32 NANDClose(NANDFileInfo*) {
    return NAND_RESULT_OK;
}

s32 NANDSafeClose(NANDFileInfo*) {
    return NAND_RESULT_OK;
}

s32 NANDCloseAsync(NANDFileInfo*, NANDCallback cb, NANDCommandBlock* block) {
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

s32 NANDSafeCloseAsync(NANDFileInfo*, NANDCallback cb, NANDCommandBlock* block) {
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

ATTRIBUTE_WEAK s32 NANDRead(NANDFileInfo*, void*, u32) {
    return NAND_RESULT_OK;
}

s32 NANDReadAsync(NANDFileInfo*, void*, u32, NANDCallback cb, NANDCommandBlock* block) {
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

ATTRIBUTE_WEAK s32 NANDGetLength(NANDFileInfo*, u32* length) {
    if (length) {
        *length = 0;
    }
    return NAND_RESULT_OK;
}

s32 NANDGetLengthAsync(NANDFileInfo*, u32* length, NANDCallback cb, NANDCommandBlock* block) {
    if (length) {
        *length = 0;
    }
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

ATTRIBUTE_WEAK s32 NANDDelete(const char*) {
    return NAND_RESULT_OK;
}

s32 NANDPrivateDelete(const char*) {
    return NAND_RESULT_OK;
}

s32 NANDPrivateDeleteAsync(const char*, NANDCallback cb, NANDCommandBlock* block) {
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

ATTRIBUTE_WEAK s32 NANDMove(const char*, const char*) {
    return NAND_RESULT_OK;
}

ATTRIBUTE_WEAK s32 NANDCheck(u32, u32, u32*) {
    return NAND_RESULT_OK;
}

ATTRIBUTE_WEAK s32 NANDWrite(NANDFileInfo*, const void*, u32) {
    return NAND_RESULT_OK;
}

s32 NANDWriteAsync(NANDFileInfo*, const void*, u32, NANDCallback cb, NANDCommandBlock* block) {
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

s32 NANDSeek(NANDFileInfo*, s32, s32) {
    return NAND_RESULT_OK;
}

s32 NANDSeekAsync(NANDFileInfo*, s32, s32, NANDCallback cb, NANDCommandBlock* block) {
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

s32 NANDPrivateCreateDirAsync(const char*, u8, u8, NANDCallback cb, NANDCommandBlock* block) {
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

ATTRIBUTE_WEAK s32 NANDGetHomeDir(char path[NAND_MAX_PATH]) {
    std::strncpy(path, "/tmp", NAND_MAX_PATH);
    return NAND_RESULT_OK;
}

ATTRIBUTE_WEAK s32 NANDGetStatus(const char*, NANDStatus*) {
    return NAND_RESULT_OK;
}

s32 NANDPrivateGetStatus(const char*, NANDStatus*) {
    return NAND_RESULT_OK;
}

s32 NANDPrivateGetStatusAsync(const char*, NANDStatus*, NANDCallback cb, NANDCommandBlock* block) {
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

s32 NANDPrivateGetTypeAsync(const char*, u8* type, NANDCallback cb, NANDCommandBlock* block) {
    if (type) {
        *type = 0;
    }
    if (cb) {
        cb(NAND_RESULT_OK, block);
    }
    return NAND_RESULT_OK;
}

s32 NANDSecretGetUsage(const char*, u32* a, u32* b) {
    if (a) *a = 0;
    if (b) *b = 0;
    return NAND_RESULT_OK;
}

void NANDInitBanner(NANDBanner* banner, u32 flag, const u16* title, const u16* comment) {
    if (banner) {
        std::memset(banner, 0, sizeof(NANDBanner));
        banner->signature = NAND_BANNER_SIGNATURE;
        banner->flag = flag;
    }
}

}
