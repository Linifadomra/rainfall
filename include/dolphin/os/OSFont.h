#ifndef _DOLPHIN_OSFONT_H_
#define _DOLPHIN_OSFONT_H_

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OS_FONT_ENCODE_ANSI 0u
#define OS_FONT_ENCODE_SJIS 1u
#define OS_FONT_ENCODE_MAX  5u

typedef struct OSFontHeader {
    u16 type;
    u16 firstChar;
    u16 lastChar;
    u16 invalChar;
    u16 ascent;
    u16 descent;
    u16 width;
    u16 leading;
    u16 cellWidth;
    u16 cellHeight;
    u32 sheetSize;
    u16 sheetFormat;
    u16 sheetRow;
    u16 sheetColumn;
    u16 sheetWidth;
    u16 sheetHeight;
    u16 widthTableOffset;
    u32 sheetImageOffset;
    u32 sheetFullSize;
} OSFontHeader;

u16 OSGetFontEncode(void);

#ifdef __cplusplus
}
#endif

#endif // _DOLPHIN_OSFONT_H_
