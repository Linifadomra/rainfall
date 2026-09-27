#include <stdio.h>
#include <string.h>

#include "dolphin/mcc.h"

static u8 s_lastError = 0;

extern "C" {

int MCCInit(enum MCC_EXI exiChannel, u8 timeout, MCC_CBSysEvent callbackSysEvent) {
    (void)exiChannel; (void)timeout; (void)callbackSysEvent;
    s_lastError = 0;
    return 1;
}

void MCCExit(void) {}

int MCCPing(void) {
    return 0;
}

int MCCEnumDevices(MCC_CBEnumDevices callbackEnumDevices) {
    (void)callbackEnumDevices;
    return 0;
}

int MCCOpen(enum MCC_CHANNEL chID, u8 blockSize, MCC_CBEvent callbackEvent) {
    (void)chID; (void)blockSize; (void)callbackEvent;
    return 1;
}

int MCCClose(enum MCC_CHANNEL chID) {
    (void)chID;
    return 1;
}

int MCCLock(enum MCC_CHANNEL chID) {
    (void)chID;
    return 1;
}

int MCCUnlock(enum MCC_CHANNEL chID) {
    (void)chID;
    return 1;
}

u8 MCCGetFreeBlocks(enum MCC_MODE mode) {
    (void)mode;
    return 0;
}

u8 MCCGetLastError(void) {
    return s_lastError;
}

int MCCGetChannelInfo(enum MCC_CHANNEL chID, MCC_Info *info) {
    (void)chID;
    if (info) {
        memset(info, 0, sizeof(*info));
    }
    return 1;
}

int MCCGetConnectionStatus(enum MCC_CHANNEL chID, enum MCC_CONNECT *connect) {
    (void)chID;
    if (connect) {
        *connect = MCC_CONNECT_CONNECTED;
    }
    return 1;
}

int MCCNotify(enum MCC_CHANNEL chID, u32 notify) {
    (void)chID; (void)notify;
    return 1;
}

u32 MCCSetChannelEventMask(enum MCC_CHANNEL chID, u32 event) {
    (void)chID; (void)event;
    return 0;
}

int MCCRead(enum MCC_CHANNEL chID, u32 offset, void *data, long size, enum MCC_SYNC_STATE async) {
    (void)chID; (void)offset; (void)size; (void)async;
    if (data && size > 0) {
        memset(data, 0, (size_t)size);
    }
    s_lastError = 0x84;
    return 0;
}

int MCCWrite(enum MCC_CHANNEL chID, u32 offset, void *data, long size, enum MCC_SYNC_STATE async) {
    (void)chID; (void)offset; (void)data; (void)size; (void)async;
    s_lastError = 0x83;
    return 0;
}

int MCCCheckAsyncDone(void) {
    return 0;
}

int MCCStreamOpen(enum MCC_CHANNEL chID, u8 blockSize) {
    (void)chID; (void)blockSize;
    return 1;
}

int MCCStreamClose(enum MCC_CHANNEL chID) {
    (void)chID;
    return 1;
}

int MCCStreamWrite(enum MCC_CHANNEL chID, void *data, u32 dataBlockSize) {
    (void)chID; (void)data; (void)dataBlockSize;
    return 0;
}

u32 MCCStreamRead(enum MCC_CHANNEL chID, void *data) {
    (void)chID; (void)data;
    return 0;
}

}
