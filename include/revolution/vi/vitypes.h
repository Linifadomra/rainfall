#ifndef VITYPES_H
#define VITYPES_H

#include "dolphin/vi/vitypes.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VI_DISPLAY_PIX_SZ 2

#define VI_FIELD_ABOVE 0
#define VI_FIELD_BELOW 1

#define VI_MAX_WIDTH_NTSC 720
#define VI_MAX_HEIGHT_NTSC 480

#define VI_MAX_WIDTH_PAL 720
#define VI_MAX_HEIGHT_PAL 574

#define VI_MAX_WIDTH_MPAL 720
#define VI_MAX_HEIGHT_MPAL 480

#define VI_MAX_WIDTH_EURGB60 VI_MAX_WIDTH_NTSC
#define VI_MAX_HEIGHT_EURGB60 VI_MAX_HEIGHT_NTSC

#ifdef __cplusplus
}
#endif

#endif  // VITYPES_H
