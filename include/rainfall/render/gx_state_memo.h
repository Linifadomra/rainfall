#ifndef RAINFALL_RENDER_GX_STATE_MEMO_H
#define RAINFALL_RENDER_GX_STATE_MEMO_H

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

void rfGXCallStateDisplayList(const void* list, u32 nbytes);
void rfGXStateMemoGetStats(u32* entries, u32* hits, u32* compiles, u32* generic);
void rfGXStateMemoClear(void);

#ifdef __cplusplus
}
#endif

#endif
