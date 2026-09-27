#include <string.h>
#include "dolphin/mcc.h"

static u8 gLastErr = 0;
static int gNextHandle = 1;

int FIOInit(enum MCC_EXI exiChannel, enum MCC_CHANNEL chID, u8 blockSize) {
    (void)exiChannel; (void)chID; (void)blockSize;
    return 1;
}

void FIOExit(void) {
}

int FIOQuery(void) {
    return 1;
}

u8 FIOGetLastError() {
    return gLastErr;
}

int FIOFopen(const char *filename, u32 mode) {
    (void)filename; (void)mode;
    return gNextHandle++;
}

int FIOFclose(int handle) {
    (void)handle;
    return 1;
}

u32 FIOFread(int handle, void *data, u32 size) {
    (void)handle; (void)data;
    (void)size;
    return 0;
}

u32 FIOFwrite(int handle, void * data, u32 size) {
    (void)handle; (void)data;
    return size;
}

u32 FIOFseek(int handle, long offset, u32 mode) {
    (void)handle; (void)offset; (void)mode;
    return 0;
}

int FIOFprintf(int handle, const char *format, ...) {
    (void)handle; (void)format;
    return 0;
}

int FIOFflush(int handle) {
    (void)handle;
    return 1;
}

int FIOFstat(int handle, struct FIO_Stat *stat) {
    (void)handle;
    if (stat) {
        memset(stat, 0, sizeof(*stat));
    }
    return 1;
}

int FIOFerror(int handle) {
    (void)handle;
    return 0;
}

int FIOFindFirst(const char *filename, struct FIO_Finddata *finddata) {
    (void)filename;
    if (finddata) {
        memset(finddata, 0, sizeof(*finddata));
    }
    return 0;
}

int FIOFindNext(struct FIO_Finddata *finddata) {
    (void)finddata;
    if (finddata) {
        memset(finddata, 0, sizeof(*finddata));
    }
    return 0;
}

u32 FIOGetAsyncBufferSize(void) {
    return 8192;
}

int FIOFreadAsync(int handle, void * data, u32 size) {
    (void)handle;
    if (data && size) {
        memset(data, 0, size);
    }
    return 1;
}

int FIOFwriteAsync(int handle, void * data, u32 size) {
    (void)handle; (void)data; (void)size;
    return 1;
}

int FIOCheckAsyncDone(u32 * result) {
    if (result) {
        *result = 0;
    }
    return 1;
}
