#ifndef _DOLPHIN_GXPIXEL
#define _DOLPHIN_GXPIXEL

#include <dolphin/gx/GXStruct.h>
#include <dolphin/gx/GXEnum.h>
#include <dolphin/mtx.h>

#ifdef __cplusplus
extern "C" {
#endif

void GXSetDispCopyFrame2Field(GXCopyMode mode);
void GXSetDispCopyYScale(f32 scale);
void GXSetFog(GXFogType type, f32 startZ, f32 endZ, f32 nearZ, f32 farZ, GXColor color);
void GXSetFogRangeAdj(GXBool enable, u16 center, const GXFogAdjTable* table);
void GXInitFogAdjTable(GXFogAdjTable* table, u16 width, const Mtx44 proj);
void GXSetFogColor(GXColor color);

#ifdef __cplusplus
}
#endif

#endif // _DOLPHIN_GXPIXEL
