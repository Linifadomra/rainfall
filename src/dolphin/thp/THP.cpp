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
    if (!RFThpDecodeVideoFrame(data, maxSize, (u8*)tileY, (u8*)tileU, (u8*)tileV, w, h)) {
        return -1;
    }
    return 0;
}

u32 THPAudioDecode(s16* audioBuffer, u8* audioFrame, s32 flag) {
    return RFThpDecodeAudioFrame(audioBuffer, audioFrame, flag);
}

s32 THPDec_Get420BufferSize(THPDec_ImageInfo* data, u16 num)
{
    if (data->samplingMode != 4) {
        OSReport("ERROR: THP only supports 4:2:0!!!");
        return 0;
    }

    return data->offset + 0x4028
         + (data->height / 2) * (num / 2) * 2
         + data->height * num;
}

s32 THPParseJpegInfo(u8* data, THPDec_JpegInfo* out)
{
    u8 hSample[4];
    u8 vSample[4];
    u8 componentId[4];
    u8 quantizationSelector[4];
    u8 marker;
    u8 componentCount;
    u8 tag[5] = "JFIF";
    u8 i;
    u8 valid;
    u32 j;
    u16 length;

    valid = 0;
    memset(out, 0, 0xC);

    {
        u8 soi0 = *data++;
        u8 soi1 = *data++;

        if (soi0 != 0xFF || soi1 != 0xD8) {
            return 0;
        }
    }

    for (;;) {
        if (*data++ != 0xFF) {
            return 0;
        }

        while ((s8) *data == 0xFF) {
            data++;
        }
        marker = *data++;

        if (marker == 0xC0) {
            out->_pad = data[4] | (data[3] << 8);
            out->val1 = data[6] | (data[5] << 8);
            componentCount = data[7];
            data += 8;

            if (componentCount != 3) {
                return 0;
            }

            for (i = 0; i < componentCount; i++) {
                u8 factors;

                componentId[i] = *data++;
                factors = *data++;
                hSample[i] = (u8) (factors >> 4);
                vSample[i] = (u8) (factors & 0xF);
                quantizationSelector[i] = *data++;
            }

            if (hSample[0] / hSample[1] == 2 &&
                hSample[0] / hSample[2] == 2)
            {
                if (vSample[0] / vSample[1] == 2 &&
                    vSample[0] / vSample[2] == 2)
                {
                    out->val2 = 4;
                } else if (vSample[0] == vSample[1] &&
                           vSample[0] == vSample[2])
                {
                    out->val2 = 2;
                }
            } else if (hSample[0] == hSample[1] &&
                       hSample[0] == hSample[2])
            {
                if (vSample[0] == vSample[1] &&
                    vSample[0] == vSample[2])
                {
                    out->val2 = 1;
                }
            } else {
                return 0;
            }
        } else if (marker == 0xE0) {
            length = *data++;
            length = (u16) ((length << 8) | *data++);
            for (i = 0; i < 5; i++) {
                componentCount = *data++;
                if (componentCount != tag[i]) {
                    return 0;
                }
            }
            valid = 1;
            for (j = 0; j < (u32) (length - 7); j++) {
                data++;
            }
        } else if (marker == 0xDA) {
            break;
        } else if (0xC0 <= marker && marker <= 0xFE) {
            length = data[1] | (data[0] << 8);
            data += 2;

            for (j = 0; j < (u32) (length - 2); j++) {
                data++;
            }
        }

        if (out->val2 != 0 && valid != 0) {
            break;
        }
    }

    return 1;
}

}
