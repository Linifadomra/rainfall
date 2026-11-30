#include "dolphin/thp.h"
#include "dolphin/os.h"
#include "dolphin/os/OSCache.h"
#include "dolphin/os/OSUtil.h"
#include "dolphin/gx/GXPriv.h"

#include "rainfall/platform/pc.h"
#include "rainfall/movie/thp_player.h"

static BOOL __THPInitFlag;

extern "C" {

BOOL THPInit() {
    __THPInitFlag = TRUE;
    return TRUE;
}

s32 THPVideoDecode(void* file, void* tileY, void* tileU, void* tileV, void* work) {
    const u8* data = (const u8*)file;
    const u8* arenaEnd = (const u8*)work;
    u32 maxSize = (arenaEnd > data) ? (u32)(arenaEnd - data) : 0;

    s32 w, h;
    if (!rainfall::movie::decodeVideoFrame(data, maxSize, (u8*)tileY, (u8*)tileU, (u8*)tileV, w, h)) {
        return -1;
    }
    return 0;
}

u32 THPAudioDecode(s16* audioBuffer, u8* audioFrame, s32 flag) {
    return rainfall::movie::decodeAudioFrame(audioBuffer, audioFrame, flag);
}

}
