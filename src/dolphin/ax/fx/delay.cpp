#include <dolphin/ax.h>
#include <dolphin/axfx.h>
#include <dolphin/gx/GXPriv.h> // for the asserts, TODO move them to somewhere better
#include <cstring>

extern "C" {

void AXFXDelayCallback(AXFX_BUFFERUPDATE* bufferUpdate, AXFX_DELAY* delay)
{
    long l, r, s;
    long* left = bufferUpdate->left;
    long* right = bufferUpdate->right;
    long* sur = bufferUpdate->surround;

    long* lBuf = delay->left + (delay->currentPos[0] * 0xA0);
    long* rBuf = delay->right + (delay->currentPos[1] * 0xA0);
    long* sBuf = delay->sur + (delay->currentPos[2] * 0xA0);

    for (u32 i = 0; i < 160; i++) {
        l = *lBuf;
        r = *rBuf;
        s = *sBuf;
        *lBuf++ = *left + (static_cast<s32>(l * delay->currentFeedback[0]) >> 7);
        *rBuf++ = *right + (static_cast<s32>(r * delay->currentFeedback[1]) >> 7);
        *sBuf++ = *sur + (static_cast<s32>(s * delay->currentFeedback[2]) >> 7);
        *left++ = static_cast<s32>(l * delay->currentOutput[0]) >> 7;
        *right++ = static_cast<s32>(r * delay->currentOutput[1]) >> 7;
        *sur++ = static_cast<s32>(s * delay->currentOutput[2]) >> 7;
    }

    delay->currentPos[0] = static_cast<s32>((delay->currentPos[0] + 1) % delay->currentSize[0]);
    delay->currentPos[1] = static_cast<s32>((delay->currentPos[1] + 1) % delay->currentSize[1]);
    delay->currentPos[2] = static_cast<s32>((delay->currentPos[2] + 1) % delay->currentSize[2]);
}

int AXFXDelaySettings(AXFX_DELAY* delay)
{
    AXFXDelayShutdown(delay);

    for (u32 i = 0; i < 3; i++) {
        delay->currentSize[i] = static_cast<s32>((((delay->delay[i] - 5) << 5) + 0x9F) / 160U);
        delay->currentPos[i] = 0;
        delay->currentFeedback[i] = static_cast<s32>((delay->feedback[i] << 7) / 100U);
        delay->currentOutput[i] = static_cast<s32>((delay->output[i] << 7) / 100U);
    }

    delay->left = static_cast<long*>(__AXFXAlloc(delay->currentSize[0] * 0xA0 * 4));
    delay->right = static_cast<long*>(__AXFXAlloc(delay->currentSize[1] * 0xA0 * 4));
    delay->sur = static_cast<long*>(__AXFXAlloc(delay->currentSize[2] * 0xA0 * 4));
    ASSERTLINE(0x47, delay->left != NULL);
    ASSERTLINE(0x48, delay->right != NULL);
    ASSERTLINE(0x49, delay->sur != NULL);

    std::memset(delay->left, 0, delay->currentSize[0] * 0xA0 * sizeof(long));
    std::memset(delay->right, 0, delay->currentSize[1] * 0xA0 * sizeof(long));
    std::memset(delay->sur, 0, delay->currentSize[2] * 0xA0 * sizeof(long));

    return 1;
}

int AXFXDelayInit(AXFX_DELAY* delay)
{
    delay->left = nullptr;
    delay->right = nullptr;
    delay->sur = nullptr;
    return AXFXDelaySettings(delay);
}

int AXFXDelayShutdown(AXFX_DELAY* delay)
{
    if (delay->left) {
        __AXFXFree(delay->left);
        delay->left = nullptr;
    }
    if (delay->right) {
        __AXFXFree(delay->right);
        delay->right = nullptr;
    }
    if (delay->sur) {
        __AXFXFree(delay->sur);
        delay->sur = nullptr;
    }
    return 1;
}

}
