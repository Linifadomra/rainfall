#include "dolphin/types.h"
#include "dolphin/ai.h"
#include "rainfall/audio/audio_engine_pc.h"

extern "C" {

void AIInit(u8* stack) {
    (void)stack;
    rainfall::audioengine::init();
}

void AIReset() {
    rainfall::audioengine::reset();
}

AIDCallback AIRegisterDMACallback(AIDCallback callback) {
    return rainfall::audioengine::setDMACallback(callback);
}

void AIInitDMA(uintptr_t start_addr, u32 length) {
    rainfall::audioengine::setDMATarget(start_addr, length);
}

BOOL AIGetDMAEnableFlag(void) {
    return rainfall::audioengine::dmaEnabled() ? TRUE : FALSE;
}

void AIStartDMA(void) {
    rainfall::audioengine::startDMA();
}

void AIStopDMA(void) {
    rainfall::audioengine::stopDMA();
}

u32 AIGetDMABytesLeft(void) {
    return 0;
}

uintptr_t AIGetDMAStartAddr(void) {
    return rainfall::audioengine::getDMAStartAddr();
}

u32 AIGetDMALength(void) {
    return rainfall::audioengine::getDMALength();
}

BOOL AICheckInit(void) {
    return rainfall::audioengine::isInitialized() ? TRUE : FALSE;
}

void AISetDSPSampleRate(u32 rate) {
    rainfall::audioengine::setSampleRate(rate);
}

u32 AIGetDSPSampleRate(void) {
    return rainfall::audioengine::getSampleRate();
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
