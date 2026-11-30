#ifndef RAINFALL_WPAD_H
#define RAINFALL_WPAD_H

// Attribution: WPAD implementation based on Aurora

#include <dolphin/mtx.h>
#include <revolution/wpad.h>

/* Screen coordinates: (-1,-1) is top-left, (1,1) is bottom-right. NULL restores mouse input on port 0. */
struct RainfallWpadPointer {
	f32 x, y;
	BOOL isValid;
};

namespace rainfall::wpad {

void update();
void shutdown();
/* Select the emulated extension independently of the host controller type. */
BOOL setDevice(s32 chan, u32 device);
/* Re-enable a channel disabled by WPADDisconnect. Physical reconnection also re-enables it. */
void reconnect(s32 chan);

void setPointer(s32 chan, const RainfallWpadPointer* pointer);
/* Acceleration in g, in KPAD axes (stationary face-up: 0,-1,0). NULL restores host sensors. */
void setAcceleration(s32 chan, const Vec* core, const Vec* nunchuk);

BOOL isInit();
BOOL isUpdating();

void setInit(BOOL init);
void setUpdating(BOOL updating);

} // namespace rainfall::wpad

#endif
