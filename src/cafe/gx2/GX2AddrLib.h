#ifndef _CAFE_GX2ADDRLIB
#define _CAFE_GX2ADDRLIB

#include <dolphin/types.h>

namespace Cafe {
namespace GX2 {

u64 surfaceElementOffset(u32 x, u32 y, u32 bitsPerElement, u32 pitch, u32 height,
                         u32 tileMode, u32 swizzle);

}
}

#endif
