#ifndef RAINFALL_WPAD_H
#define RAINFALL_WPAD_H

// Attribution: Thanks to Shibbo for the original implementation in Aurora https://github.com/shibbo/aurora

#include <dolphin/mtx.h>
#include <revolution/wpad.h>

#ifdef __cplusplus
extern "C" {
#endif

void rainfall_wpad_update(void);
void rainfall_wpad_shutdown(void);
/* Select the emulated extension independently of the host controller type. */
BOOL rainfall_wpad_set_device(s32 chan, u32 device);
/* Re-enable a channel disabled by WPADDisconnect. Physical reconnection also re-enables it. */
void rainfall_wpad_reconnect(s32 chan);

/* Screen coordinates: (-1,-1) is top-left, (1,1) is bottom-right. NULL restores mouse input on port 0. */
typedef struct RainfallWpadPointer {
	f32 x, y;
	BOOL isValid;
} RainfallWpadPointer;

void rainfall_wpad_set_pointer(s32 chan, const RainfallWpadPointer* pointer);
/* Acceleration in g, in KPAD axes (stationary face-up: 0,-1,0). NULL restores host sensors. */
void rainfall_wpad_set_acceleration(s32 chan, const Vec* core, const Vec* nunchuk);

BOOL rainfall_wpad_is_init();
BOOL rainfall_wpad_is_updating();

void rainfall_wpad_set_init(BOOL init);
void rainfall_wpad_set_updating(BOOL updating);

#ifdef __cplusplus
}
#endif
#endif
