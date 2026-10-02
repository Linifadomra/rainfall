#ifndef _DOLPHIN_OSARENA
#define _DOLPHIN_OSARENA

#include <dolphin/types.h>

void* OSGetArenaLo(void);
void* OSGetArenaHi(void);
void* OSGetMEM1ArenaLo(void);
void* OSGetMEM1ArenaHi(void);
void OSSetArenaLo(void* addr);
void OSSetArenaHi(void* addr);
void OSSetMEM1ArenaLo(void* addr);
void OSSetMEM1ArenaHi(void* addr);
void* OSAllocFromArenaLo(u32 size, u32 align);
void* OSAllocFromMEM1ArenaLo(u32 size, u32 align);

void* OSGetMEM2ArenaLo(void);
void* OSGetMEM2ArenaHi(void);
void OSSetMEM2ArenaLo(void* addr);
void OSSetMEM2ArenaHi(void* addr);

#endif // _DOLPHIN_OSARENA
