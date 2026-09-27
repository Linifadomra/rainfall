#include "dolphin/types.h"
#include "dolphin/ai.h"
#include "rainfall/audio/ai/audio_engine_pc.h"

extern "C" {

void AIInit(u8* stack) {
    (void)stack;
    rfAudioEngineInit();
}

void AIReset() {
    rfAudioEngineReset();
}

AIDCallback AIRegisterDMACallback(AIDCallback callback) {
    return rfAudioEngineSetDMACallback(callback);
}

void AIInitDMA(uintptr_t start_addr, u32 length) {
    rfAudioEngineSetDMATarget(start_addr, length);
}

BOOL AIGetDMAEnableFlag(void) {
    return rfAudioEngineDMAEnabled() ? TRUE : FALSE;
}

void AIStartDMA(void) {
    rfAudioEngineStartDMA();
}

void AIStopDMA(void) {
    rfAudioEngineStopDMA();
}

u32 AIGetDMABytesLeft(void) {
    return 0;
}

uintptr_t AIGetDMAStartAddr(void) {
    return rfAudioEngineGetDMAStartAddr();
}

u32 AIGetDMALength(void) {
    return rfAudioEngineGetDMALength();
}

BOOL AICheckInit(void) {
    return rfAudioEngineIsInitialized() ? TRUE : FALSE;
}

void AISetDSPSampleRate(u32 rate) {
    rfAudioEngineSetSampleRate(rate);
}

u32 AIGetDSPSampleRate(void) {
    return rfAudioEngineGetSampleRate();
}

AISCallback AIRegisterStreamCallback(AISCallback callback) {
    (void)callback;
    return NULL;
}

u32 AIGetStreamSampleCount(void) { return 0; }
void AIResetStreamSampleCount(void) {}
void AISetStreamTrigger(u32 trigger) { (void)trigger; }
u32 AIGetStreamTrigger(void) { return 0; }
void AISetStreamPlayState(u32 state) { (void)state; }
u32 AIGetStreamPlayState(void) { return 0; }
void AISetStreamSampleRate(u32 rate) { (void)rate; }
u32 AIGetStreamSampleRate(void) { return 32000; }
void AISetStreamVolLeft(u8 vol) { (void)vol; }
u8 AIGetStreamVolLeft(void) { return 0; }
void AISetStreamVolRight(u8 vol) { (void)vol; }
u8 AIGetStreamVolRight(void) { return 0; }

}
