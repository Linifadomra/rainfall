#ifndef _DOLPHIN_OSRESETSW_H_
#define _DOLPHIN_OSRESETSW_H_

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef BOOL (*OSResetSWCallback)(void);

OSResetSWCallback OSSetResetSWCallback(OSResetSWCallback callback);
BOOL OSGetResetSwitchState(void);
BOOL OSGetResetButtonState(void);

#ifdef __cplusplus
}
#endif

#endif // _DOLPHIN_OSRESETSW_H_
