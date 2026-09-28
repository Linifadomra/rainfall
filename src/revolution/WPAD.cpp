#include "revolution/kpad.h"
#include "revolution/wpad.h"
#include <cstring>

extern "C" {

KPADInsideStatus inside_kpads[4] = {};

void KPADInit() {}

void KPADReset(void) {}

void KPADSetBtnRepeat(s32, f32, f32) {}

void KPADSetSensorHeight(s32, f32) {}

void KPADSetAccParam(s32, f32, f32) {}

void KPADSetPosParam(s32, f32, f32) {}

void KPADSetHoriParam(s32, f32, f32) {}

void KPADSetDistParam(s32, f32, f32) {}

s32 KPADRead(s32 chan, KPADStatus status[], u32 length) {
    if (status && length > 0) {
        std::memset(status, 0, sizeof(KPADStatus) * length);
        return 1;
    }
    return 0;
}

void WPADInit(void) {}

void WPADRead(s32 chan, void* status) {
    if (status) {
        std::memset(status, 0, sizeof(WPADStatus));
    }
}

s32 WPADSetDataFormat(s32 chan, u32 fmt) {
    return WPAD_RESULT_SUCCESS;
}

u32 WPADGetDataFormat(s32 chan) {
    return 0;
}

u32 WPADGetWorkMemorySize(void) {
    return 0x1000;
}

void WPADRegisterAllocator(WPADAlloc, WPADFree) {}

void WPADDisconnect(s32) {}

u8 WPADGetSensorBarPosition(void) {
    return 0;
}

WPADExtensionCallback WPADSetExtensionCallback(s32, WPADExtensionCallback cb) {
    return nullptr;
}

WPADConnectCallback WPADSetConnectCallback(s32, WPADConnectCallback callback) {
    return nullptr;
}

WPADSamplingCallback WPADSetSamplingCallback(s32 chan, WPADSamplingCallback callback) {
    return nullptr;
}

s32 WPADProbe(s32 chan, u32* type) {
    if (type) {
        *type = WPAD_DEV_CORE;
    }
    return WPAD_RESULT_SUCCESS;
}

void WPADSetAutoSleepTime(u8) {}

s32 WPADGetInfoAsync(s32 chan, WPADInfo* info, WPADCallback cb) {
    if (info) {
        std::memset(info, 0, sizeof(WPADInfo));
        info->dpd = 1;
        info->battery = 4;
    }
    if (cb) {
        cb(chan, WPAD_RESULT_SUCCESS);
    }
    return WPAD_RESULT_SUCCESS;
}

s32 WPADControlSpeaker(s32 chan, u32, WPADCallback cb) {
    if (cb) {
        cb(chan, WPAD_RESULT_SUCCESS);
    }
    return WPAD_RESULT_SUCCESS;
}

BOOL WPADCanSendStreamData(s32) {
    return FALSE;
}

s32 WPADSendStreamData(s32, void*, u16) {
    return WPAD_RESULT_SUCCESS;
}

BOOL WPADIsSpeakerEnabled(s32) {
    return FALSE;
}

u8 WPADGetSpeakerVolume(void) {
    return 0;
}

void WPADControlMotor(s32, u32) {}

s32 WPADReadFaceData(s32 chan, void* buf, u32 size, u32 addr, WPADCallback callback) {
    if (callback) {
        callback(chan, WPAD_RESULT_SUCCESS);
    }
    return WPAD_RESULT_SUCCESS;
}

}
