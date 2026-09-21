#include "dolphin/types.h"
#include "dolphin/ax.h"

typedef void (*AXUserCallback)(void);

extern "C" {

void AXInit(void) {}

void AXInitEx(u32 mode) {
    (void)mode;
}

void AXQuit(void) {
}

AXUserCallback AXRegisterCallback(AXUserCallback callback) {
    (void)callback;
    return NULL;
}

void AXSetMode(u32 mode) { (void)mode; }
u32 AXGetMode(void) { return 0; }
void AXSetMaxDspCycles(u32 cycles) { (void)cycles; }
u32 AXGetMaxDspCycles(void) { return 0; }
u32 AXGetDspCycles(void) { return 0; }
AXVPB* AXAcquireVoice(u32 prio, void (*callback)(void *), u32 user) {
    (void)prio; (void)callback; (void)user;
    return NULL;
}
void AXFreeVoice(AXVPB* p) { (void)p; }
void AXSetVoiceState(AXVPB* p, u16 state) { (void)p; (void)state; }

}
