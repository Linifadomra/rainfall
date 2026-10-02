#include "revolution/sc.h"

extern "C" {

u8 SCGetAspectRatio(void) {
    return SC_ASPECT_RATIO_16x9;
}

s8 SCGetDisplayOffsetH(void) {
    return 0;
}

u8 SCGetEuRgb60Mode(void) {
    return SC_EURGB60_MODE_OFF;
}

BOOL SCGetIdleMode(SCIdleModeInfo* info) {
    return FALSE;
}


static u8 g_scLanguage = SC_LANG_ENGLISH;
u8 SCGetLanguage(void) {
    return g_scLanguage;
}

u8* __SCGetConfBuf(void) {
    return nullptr;
}

u32 __SCGetConfBufSize(void) {
    return 0;
}

void SCInit(void) {}

u32 SCCheckStatus(void) {
    return SC_STATUS_OK;
}

u32 SCGetCounterBias(void) {
    return 0;
}

u8 SCGetSoundMode(void) {
    return SC_SOUND_MODE_STEREO;
}

u8 SCGetProgressiveMode(void) {
    return SC_PROGRESSIVE_MODE_ON;
}

BOOL SCFindByteArrayItem(void*, u32, SCItemID) {
    return FALSE;
}

BOOL SCFindU8Item(u8*, SCItemID) {
    return FALSE;
}

BOOL SCFindS8Item(s8*, SCItemID) {
    return FALSE;
}

BOOL SCFindU32Item(u32*, SCItemID) {
    return FALSE;
}

static s8 g_scProductGameRegion = SC_PRODUCT_GAME_REGION_US;
s8 SCGetProductGameRegion(void) {
    return g_scProductGameRegion;
}

BOOL __SCF1(const char*, char*, u32) {
    return FALSE;
}

s8 SCGetProductArea(void) {
    return 1;
}

u8 SCGetScreenSaverMode(void) {
    return 0;
}

u32 SCGetBtDpdSensibility(void) {
    return 0;
}

u8 SCGetWpadSensorBarPosition(void) {
    return 0;
}

u8 SCGetWpadMotorMode(void) {
    return 0;
}

u8 SCGetWpadSpeakerVolume(void) {
    return 0;
}

BOOL SCGetBtDeviceInfoArray(SCBtDeviceInfoArray* info) {
    return FALSE;
}

BOOL SCGetBtCmpDevInfoArray(SCBtCmpDevInfoArray* array) {
    return FALSE;
}

BOOL SCSetBtCmpDevInfoArray(const SCBtCmpDevInfoArray* array) {
    return FALSE;
}

BOOL SCSetBtDeviceInfoArray(const SCBtDeviceInfoArray*) {
    return FALSE;
}

void SCFlushAsync(SCFlushCallback cb) {
    if (cb) {
        cb(0);
    }
}

BOOL SCSetWpadSpeakerVolume(u8 volume) {
    return TRUE;
}

BOOL SCSetWpadMotorMode(u8 mode) {
    return TRUE;
}

BOOL SCReplaceByteArrayItem(const void*, u32, SCItemID) {
    return FALSE;
}

BOOL SCReplaceU8Item(u8 value, SCItemID item) {
    switch(item) {
        case SC_ITEM_ID_IPL_LANGUAGE:
            g_scLanguage = value;
            return TRUE;
        case SC_ITEM_ID_IPL_REGION_RAINFALL:
            g_scProductGameRegion = value;
            return TRUE;
        default: 
            return FALSE;
    }
}

s32 SCReloadConfFileAsync(u8*, u32, SCReloadConfFileCallback cb) {
    if (cb) {
        cb(0);
    }
    return 0;
}

}
