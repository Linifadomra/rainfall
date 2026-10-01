#ifndef PC_DOLPHIN_GBA_H
#define PC_DOLPHIN_GBA_H

#include "dolphin/types.h"
#include "dolphin/si.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GBA_JOY_BOOT            0x400
#define GBA_MAX_CHANNEL         4

typedef void (*GBACallback)(s32 chan, s32 ret);

static inline void GBAInit(void) {}
static inline s32 GBAReset(s32 chan, u8* status) { (void)chan; (void)status; return -1; }
static inline s32 GBAGetStatus(s32 chan, u8* status) { (void)chan; (void)status; return -1; }
static inline s32 GBARead(s32 chan, u8* dst, u8* status) { (void)chan; (void)dst; (void)status; return -1; }
static inline s32 GBAWrite(s32 chan, const u8* src, u8* status) { (void)chan; (void)src; (void)status; return -1; }

#ifdef __cplusplus
}
#endif

#endif // PC_DOLPHIN_GBA_H
