#include <dolphin/axfx.h>
#include <cstring>
#include <cmath>

extern "C" {

static void DLsetdelay(AXFX_REVSTD_DELAYLINE* dl, long lag)
{
    dl->outPoint = dl->inPoint - (lag * 4);
    while (dl->outPoint < 0) {
        dl->outPoint += dl->length;
    }
}

static void DLcreate(AXFX_REVSTD_DELAYLINE* dl, long max_length)
{
    dl->length = (max_length * 4);
    dl->inputs = static_cast<float*>(__AXFXAlloc(max_length * 4));
    std::memset(dl->inputs, 0, max_length * 4);
    dl->lastOutput = 0.0f;
    DLsetdelay(dl, max_length >> 1);
    dl->inPoint = 0;
    dl->outPoint = 0;
}

static void DLdelete(AXFX_REVSTD_DELAYLINE* dl)
{
    __AXFXFree(dl->inputs);
}

static int ReverbSTDCreate(AXFX_REVSTD_WORK* rv, float coloration, float time,
                           float mix, float damping, float predelay)
{
    static long lens[4] = { 0x000006FD, 0x000007CF, 0x000001B1, 0x00000095 };

    if ((coloration < 0.0f) || (coloration > 1.0f) || (time < 0.01f) ||
        (time > 10.0f) || (mix < 0.0f) || (mix > 1.0f) || (damping < 0.0f) ||
        (damping > 1.0f) || (predelay < 0.0f) || (predelay > 0.1f))
    {
        return 0;
    }

    std::memset(rv, 0, sizeof(AXFX_REVSTD_WORK));

    for (u8 k = 0; k < 3; k++) {
        for (u8 i = 0; i < 2; i++) {
            DLcreate(&rv->C[i + (k * 2)], lens[i] + 2);
            DLsetdelay(&rv->C[i + (k * 2)], lens[i]);
            rv->combCoef[i + (k * 2)] =
                std::pow(10.0f, (lens[i] * -3) / (32000.0f * time));
        }
        for (u8 i = 0; i < 2; i++) {
            DLcreate(&rv->AP[i + (k * 2)], lens[i + 2] + 2);
            DLsetdelay(&rv->AP[i + (k * 2)], lens[i + 2]);
        }
        rv->lpLastout[k] = 0.0f;
    }

    rv->allPassCoeff = coloration;
    rv->level = mix;
    rv->damping = damping;
    if (rv->damping < 0.05f) {
        rv->damping = 0.05f;
    }
    rv->damping = (1.0f - (0.05f + (0.8f * rv->damping)));

    if (0.0f != predelay) {
        rv->preDelayTime = static_cast<long>(32000.0f * predelay);
        for (u8 i = 0; i < 3; i++) {
            rv->preDelayLine[i] = static_cast<float*>(__AXFXAlloc(rv->preDelayTime * 4));
            std::memset(rv->preDelayLine[i], 0, rv->preDelayTime * 4);
            rv->preDelayPtr[i] = rv->preDelayLine[i];
        }
    } else {
        rv->preDelayTime = 0;
        for (u8 i = 0; i < 3; i++) {
            rv->preDelayPtr[i] = nullptr;
            rv->preDelayLine[i] = nullptr;
        }
    }

    return 1;
}

static int ReverbSTDModify(AXFX_REVSTD_WORK* rv, float coloration, float time,
                           float mix, float damping, float predelay)
{
    if ((coloration < 0.0f) || (coloration > 1.0f) || (time < 0.01f) ||
        (time > 10.0f) || (mix < 0.0f) || (mix > 1.0f) || (damping < 0.0f) ||
        (damping > 1.0f) || (predelay < 0.0f) || (predelay > 100.0f))
    {
        return 0;
    }

    rv->allPassCoeff = coloration;
    rv->level = mix;
    rv->damping = damping;
    if (rv->damping < 0.05f) {
        rv->damping = 0.05f;
    }
    rv->damping = (1.0f - (0.05f + (0.8f * rv->damping)));

    for (u8 i = 0; i < 6; i++) {
        DLdelete(&rv->AP[i]);
    }
    for (u8 i = 0; i < 6; i++) {
        DLdelete(&rv->C[i]);
    }
    if (rv->preDelayTime) {
        for (u8 i = 0; i < 3; i++) {
            __AXFXFree(rv->preDelayLine[i]);
        }
    }

    return ReverbSTDCreate(rv, coloration, time, mix, damping, predelay);
}

static void HandleReverb(s32* sptr, AXFX_REVSTD_WORK* rv)
{
    for (u8 k = 0; k < 3; k++) {
        AXFX_REVSTD_DELAYLINE* C = &rv->C[k * 2];
        AXFX_REVSTD_DELAYLINE* AP = &rv->AP[k * 2];
        const float combCoef0 = rv->combCoef[k * 2 + 0];
        const float combCoef1 = rv->combCoef[k * 2 + 1];
        const float allPassCoeff = rv->allPassCoeff;
        const float damping = rv->damping;
        float lpLastout = rv->lpLastout[k];

        const bool hasPreDelay = rv->preDelayTime != 0;
        float* preDelayLine = hasPreDelay ? rv->preDelayLine[k] : nullptr;
        float* preDelayPtr = hasPreDelay ? rv->preDelayPtr[k] : nullptr;
        float* preDelayEnd = hasPreDelay ? preDelayLine + rv->preDelayTime : nullptr;

        for (u32 n = 0; n < 160; n++) {
            const float input = static_cast<float>(sptr[n]);

            float delayed = input;
            if (hasPreDelay) {
                delayed = *preDelayPtr;
                *preDelayPtr = input;
                ++preDelayPtr;
                if (preDelayPtr == preDelayEnd) {
                    preDelayPtr = preDelayLine;
                }
            }

            auto combStep = [&](AXFX_REVSTD_DELAYLINE& dl, float coef) -> float {
                float* in = dl.inputs;
                const long len = dl.length;
                const float out = in[dl.outPoint / 4];
                in[dl.inPoint / 4] = coef * dl.lastOutput + delayed;
                dl.lastOutput = out;
                dl.inPoint += 4;
                if (dl.inPoint >= len) dl.inPoint = 0;
                dl.outPoint += 4;
                if (dl.outPoint >= len) dl.outPoint = 0;
                return out;
            };

            float combSum = combStep(C[0], combCoef0);
            combSum += combStep(C[1], combCoef1);

            float damped = combSum * 0.3f;
            damped += damping * lpLastout;
            lpLastout = damped;

            auto allpassStep = [&](AXFX_REVSTD_DELAYLINE& dl, float x) -> float {
                float* in = dl.inputs;
                const long len = dl.length;
                const float delayedOut = in[dl.outPoint / 4];
                const float y = allPassCoeff * x + delayedOut;
                in[dl.inPoint / 4] = y;
                const float out = delayedOut - allPassCoeff * y;
                dl.inPoint += 4;
                if (dl.inPoint >= len) dl.inPoint = 0;
                dl.outPoint += 4;
                if (dl.outPoint >= len) dl.outPoint = 0;
                return out;
            };

            float ap = allpassStep(AP[0], damped);
            ap = allpassStep(AP[1], ap);

            sptr[n] = static_cast<s32>(ap);
        }

        rv->lpLastout[k] = lpLastout;
        if (hasPreDelay) {
            rv->preDelayPtr[k] = preDelayPtr;
        }

        sptr += 160;
    }
}

static void ReverbSTDCallback(long* left, const long* right, const long* surround,
                              AXFX_REVSTD_WORK* rv)
{
    (void) right;
    (void) surround;
    HandleReverb(reinterpret_cast<s32*>(left), rv);
}

static void ReverbSTDFree(AXFX_REVSTD_WORK* rv)
{
    for (u8 i = 0; i < 6; i++) {
        DLdelete(&rv->AP[i]);
    }
    for (u8 i = 0; i < 6; i++) {
        DLdelete(&rv->C[i]);
    }
    if (rv->preDelayTime) {
        for (u8 i = 0; i < 3; i++) {
            __AXFXFree(rv->preDelayLine[i]);
        }
    }
}

int AXFXReverbStdInit(AXFX_REVERBSTD* rev)
{
    rev->tempDisableFX = 0;
    return ReverbSTDCreate(&rev->rv, rev->coloration, rev->time, rev->mix,
                           rev->damping, rev->preDelay);
}

int AXFXReverbStdShutdown(AXFX_REVERBSTD* rev)
{
    ReverbSTDFree(&rev->rv);
    return 1;
}

int AXFXReverbStdSettings(AXFX_REVERBSTD* rev)
{
    rev->tempDisableFX = 1;
    ReverbSTDModify(&rev->rv, rev->coloration, rev->time, rev->mix,
                    rev->damping, rev->preDelay);
    rev->tempDisableFX = 0;
    return 1;
}

void AXFXReverbStdCallback(AXFX_BUFFERUPDATE* bufferUpdate, AXFX_REVERBSTD* reverb)
{
    if (reverb->tempDisableFX == 0) {
        ReverbSTDCallback(bufferUpdate->left, bufferUpdate->right,
                          bufferUpdate->surround, &reverb->rv);
    }
}

}