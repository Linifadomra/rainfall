#include <dolphin/axfx.h>

#include <cmath>
#include <cstring>

extern "C" {

static void DLsetdelay(AXFX_REVHI_DELAYLINE* dl, long lag)
{
    dl->outPoint = dl->inPoint - (lag * 4);
    while (dl->outPoint < 0) {
        dl->outPoint += dl->length;
    }
}

static void DLcreate(AXFX_REVHI_DELAYLINE* dl, long max_length)
{
    dl->length = (max_length * 4);
    dl->inputs = static_cast<float*>(__AXFXAlloc(max_length << 2));
    std::memset(dl->inputs, 0, max_length << 2);
    dl->lastOutput = 0.0f;
    DLsetdelay(dl, max_length >> 1);
    dl->inPoint = 0;
    dl->outPoint = 0;
}

static void DLdelete(AXFX_REVHI_DELAYLINE* dl)
{
    __AXFXFree(dl->inputs);
}

static int ReverbHICreate(AXFX_REVHI_WORK* rv, float coloration, float time,
                          float mix, float damping, float preDelay,
                          float crosstalk)
{
    static long lens[8] = { 0x000006FD, 0x000007CF, 0x0000091D, 0x000001B1,
                            0x00000095, 0x0000002F, 0x00000049, 0x00000043 };

    if ((coloration < 0.0f) || (coloration > 1.0f) || (time < 0.01f) ||
        (time > 10.0f) || (mix < 0.0f) || (mix > 1.0f) || (crosstalk < 0.0f) ||
        (crosstalk > 1.0f) || (damping < 0.0f) || (damping > 1.0f) ||
        (preDelay < 0.0f) || (preDelay > 0.1f))
    {
        return 0;
    }

    std::memset(rv, 0, sizeof(AXFX_REVHI_WORK));

    for (u8 k = 0; k < 3; k++) {
        for (u8 i = 0; i < 3; i++) {
            DLcreate(&rv->C[i + (k * 3)], lens[i] + 2);
            DLsetdelay(&rv->C[i + (k * 3)], lens[i]);
            rv->combCoef[i + (k * 3)] =
                powf(10.0f, (lens[i] * -3) / (32000.0f * time));
        }
        for (u8 i = 0; i < 2; i++) {
            DLcreate(&rv->AP[i + (k * 3)], lens[i + 3] + 2);
            DLsetdelay(&rv->AP[i + (k * 3)], lens[i + 3]);
        }
        DLcreate(&rv->AP[2 + (k * 3)], lens[k + 5] + 2);
        DLsetdelay(&rv->AP[2 + (k * 3)], lens[k + 5]);
        rv->lpLastout[k] = 0.0f;
    }

    rv->allPassCoeff = coloration;
    rv->level = mix;
    rv->crosstalk = crosstalk;
    rv->damping = damping;
    if (rv->damping < 0.05f) {
        rv->damping = 0.05f;
    }
    rv->damping = (1.0f - (0.05f + (0.8f * rv->damping)));

    if (0.0f != preDelay) {
        rv->preDelayTime = static_cast<long>(32000.0f * preDelay);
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

static int ReverbHIModify(AXFX_REVHI_WORK* rv, float coloration, float time,
                          float mix, float damping, float preDelay,
                          float crosstalk)
{
    if ((coloration < 0.0f) || (coloration > 1.0f) || (time < 0.01f) ||
        (time > 10.0f) || (mix < 0.0f) || (mix > 1.0f) || (crosstalk < 0.0f) ||
        (crosstalk > 1.0f) || (damping < 0.0f) || (damping > 1.0f) ||
        (preDelay < 0.0f) || (preDelay > 100.0f))
    {
        return 0;
    }

    rv->allPassCoeff = coloration;
    rv->level = mix;
    rv->crosstalk = crosstalk;
    rv->damping = damping;
    if (rv->damping < 0.05f) {
        rv->damping = 0.05f;
    }
    rv->damping = (1.0f - (0.05f + (0.8f * rv->damping)));

    for (u8 i = 0; i < 9; i++) {
        DLdelete(&rv->AP[i]);
    }
    for (u8 i = 0; i < 9; i++) {
        DLdelete(&rv->C[i]);
    }
    if (rv->preDelayTime) {
        for (u8 i = 0; i < 3; i++) {
            __AXFXFree(rv->preDelayLine[i]);
        }
    }

    return ReverbHICreate(rv, coloration, time, mix, damping, preDelay,
                          crosstalk);
}

// Mixes L/R with a crosstalk coefficient: out_l = l*cross + r*invcross (scaled by
// 0.6), out_r = r*cross + l*invcross, processed as pairs of samples.
void DoCrossTalk(long* l, long* r, float cross, float invcross)
{
    constexpr u32 kNumSamples = 160;
    for (u32 i = 0; i < kNumSamples; i++) {
        const float lf = static_cast<float>(l[i]);
        const float rf = static_cast<float>(r[i]);

        const float newL = (lf * cross + rf * invcross) * 0.6f;
        const float newR = (rf * cross + lf * invcross) * 0.6f;

        l[i] = static_cast<s32>(newL);
        r[i] = static_cast<s32>(newR);
    }
}

static void HandleReverb(s32* sptr, AXFX_REVHI_WORK* rv, long k)
{
    AXFX_REVHI_DELAYLINE* C = &rv->C[k * 3];
    AXFX_REVHI_DELAYLINE* AP = &rv->AP[k * 3];
    const float combCoef0 = rv->combCoef[k * 3 + 0];
    const float combCoef1 = rv->combCoef[k * 3 + 1];
    const float combCoef2 = rv->combCoef[k * 3 + 2];
    const float allPassCoeff = rv->allPassCoeff;
    const float damping = rv->damping;
    const float level = rv->level;
    const float wet = level * 0.6f;
    const float dry = 0.6f - wet;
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

        // 3 parallel combs
        auto combStep = [&](AXFX_REVHI_DELAYLINE& dl, float coef) -> float {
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
        combSum += combStep(C[2], combCoef2);

        // damping lowpass
        float damped = combSum * 0.3f;
        damped += damping * lpLastout;
        lpLastout = damped;

        // 3 series allpass
        auto allpassStep = [&](AXFX_REVHI_DELAYLINE& dl, float x) -> float {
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
        ap = allpassStep(AP[2], ap);

        const float outSample = dry * input + wet * ap;
        sptr[n] = static_cast<s32>(outSample);
    }

    rv->lpLastout[k] = lpLastout;
    if (hasPreDelay) {
        rv->preDelayPtr[k] = preDelayPtr;
    }
}

static void ReverbHICallback(long* left, long* right, long* surround,
                             AXFX_REVHI_WORK* rv)
{
    for (u8 k = 0; k < 3; k++) {
        switch (k) {
        case 0:
            if (0.0f != rv->crosstalk) {
                DoCrossTalk(left, right,
                           0.5f * rv->crosstalk, 1.0f - (0.5f * rv->crosstalk));
            }
            HandleReverb(reinterpret_cast<s32*>(left), rv, 0);
            break;
        case 1:
            HandleReverb(reinterpret_cast<s32*>(right), rv, 1);
            break;
        case 2:
            HandleReverb(reinterpret_cast<s32*>(surround), rv, 2);
            break;
        }
    }
}

static void ReverbHIFree(AXFX_REVHI_WORK* rv)
{
    for (u8 i = 0; i < 9; i++) {
        DLdelete(&rv->AP[i]);
    }
    for (u8 i = 0; i < 9; i++) {
        DLdelete(&rv->C[i]);
    }
    if (rv->preDelayTime) {
        for (u8 i = 0; i < 3; i++) {
            __AXFXFree(rv->preDelayLine[i]);
        }
    }
}

int AXFXReverbHiInit(AXFX_REVERBHI* rev)
{
    rev->tempDisableFX = 0;
    return ReverbHICreate(&rev->rv, rev->coloration, rev->time, rev->mix,
                          rev->damping, rev->preDelay, rev->crosstalk);
}

int AXFXReverbHiShutdown(AXFX_REVERBHI* rev)
{
    ReverbHIFree(&rev->rv);
    return 1;
}

int AXFXReverbHiSettings(AXFX_REVERBHI* rev)
{
    rev->tempDisableFX = 1;
    ReverbHIModify(&rev->rv, rev->coloration, rev->time, rev->mix,
                   rev->damping, rev->preDelay, rev->crosstalk);
    rev->tempDisableFX = 0;
    return 1;
}

void AXFXReverbHiCallback(AXFX_BUFFERUPDATE* bufferUpdate, AXFX_REVERBHI* reverb)
{
    if (reverb->tempDisableFX == 0) {
        ReverbHICallback(bufferUpdate->left, bufferUpdate->right,
                         bufferUpdate->surround, &reverb->rv);
    }
}

}
