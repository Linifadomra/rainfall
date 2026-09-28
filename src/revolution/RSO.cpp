#include "revolution/rso.h"

// TODO: stub
BOOL RSOListInit(void*) {
    return FALSE;
}

BOOL RSOLinkList(void*, void*) {
    return FALSE;
}

BOOL RSOIsImportSymbolResolvedAll(const RSOObjectHeader*) {
    return FALSE;
}

int RSOGetJumpCodeSize(const RSOObjectHeader*) {
    return 0;
}

void RSOMakeJumpCode(const RSOObjectHeader*, void*) {
}

void* RSOFindExportSymbolAddr(const RSOObjectHeader*, const char*) {
    return nullptr;
}

int RSOLinkJump(RSOObjectHeader*, const RSOObjectHeader*, void*) {
    return 0;
}
