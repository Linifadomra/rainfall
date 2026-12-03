#include "rainfall/dev/validate.h"
#include "rainfall/dev/core.h"
#include "rainfall/dev/stats.h"

#if RAINFALL_DEV_MODE

#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cmath>

bool rainfall::dev::isGarbageU32(u32 val) {
    return val == 0xCCCCCCCC || val == 0xCDCDCDCD ||
           val == 0xDDDDDDDD || val == 0xFDFDFDFD ||
           val == 0xFEEEFEEE || val == 0xABABABAB ||
           val == 0xBAADF00D || val == 0xDEADBEEF;
}

bool rainfall::dev::isGarbageF32(f32 val) {
    u32 bits;
    memcpy(&bits, &val, 4);
    u32 exp = (bits >> 23) & 0xFF;
    u32 mantissa = bits & 0x7FFFFF;
    if (exp == 0xFF) return true;
    if (exp == 0 && mantissa != 0) return true;
    if (rainfall::dev::isGarbageU32(bits)) return true;
    if (fabsf(val) > 1e15f) return true;
    return false;
}

bool rainfall::dev::isGarbagePtr(const void* ptr) {
    if (!ptr) return false;
    uintptr_t p = (uintptr_t)ptr;
    if (rainfall::dev::isGarbageU32((u32)(p & 0xFFFFFFFF))) return true;
    if (p < 0x10000) return true;
#if defined(_WIN64) || defined(__LP64__)
    if (rainfall::dev::isGarbageU32((u32)(p >> 32))) return true;
#endif
    return false;
}

bool rainfall::dev::isGarbageMtx34(const f32 mtx[3][4]) {
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            if (rainfall::dev::isGarbageF32(mtx[r][c])) return true;
    return false;
}

bool rainfall::dev::isGarbageMtx44(const f32 mtx[4][4]) {
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            if (rainfall::dev::isGarbageF32(mtx[r][c])) return true;
    return false;
}

namespace rainfall::dev {
static void addError(rainfall::dev::ValidationResult* r, const char* fmt, ...) {
    if (r->errorCount >= rainfall::dev::kValidateMaxMessages) return;
    va_list args;
    va_start(args, fmt);
    vsnprintf(r->errors[r->errorCount], rainfall::dev::kValidateMsgSize, fmt, args);
    va_end(args);
    r->errorCount++;
}

static void addWarning(rainfall::dev::ValidationResult* r, const char* fmt, ...) {
    if (r->warningCount >= rainfall::dev::kValidateMaxMessages) return;
    va_list args;
    va_start(args, fmt);
    vsnprintf(r->warnings[r->warningCount], rainfall::dev::kValidateMsgSize, fmt, args);
    va_end(args);
    r->warningCount++;
}
} // namespace rainfall::dev


rainfall::dev::ValidationResult rainfall::dev::validateDrawState(const rainfall::gx::State* state, u32 drawIndex) {
    rainfall::dev::ValidationResult result = {};

    if (state->numTevStages == 0) {
        addWarning(&result, "numTevStages is 0 (will default to 1)");
    }
    if (state->numTevStages > 16) {
        addError(&result, "numTevStages=%u exceeds maximum 16", state->numTevStages);
    }

    for (u8 i = 0; i < state->numTevStages && i < 16; i++) {
        const rainfall::TevStage* s = &state->tevStages[i];

        if ((u8)s->texMapId < 8) {
            if (!state->textures[(u8)s->texMapId].valid) {
                addError(&result, "TEV stage %u refs texMap %u but it's not valid", i, (u8)s->texMapId);
            } else if (!state->textures[(u8)s->texMapId].gpuTexture) {
                addError(&result, "TEV stage %u refs texMap %u: valid but gpuTexture=NULL", i, (u8)s->texMapId);
            }
        }
    }

    for (int i = 0; i < 8; i++) {
        if (!state->textures[i].valid) continue;
        if (rainfall::dev::isGarbagePtr(state->textures[i].data)) {
            addError(&result, "texture[%d].data=0x%016llX looks like garbage", i, (unsigned long long)(uintptr_t)state->textures[i].data);
        }
        if (state->textures[i].width == 0 || state->textures[i].height == 0) {
            addWarning(&result, "texture[%d] has zero dimensions (%ux%u)", i,
                       state->textures[i].width, state->textures[i].height);
        }
        if (state->textures[i].width > 2048 || state->textures[i].height > 2048) {
            addWarning(&result, "texture[%d] unusually large (%ux%u)", i,
                       state->textures[i].width, state->textures[i].height);
        }
    }

    if (rainfall::dev::isGarbageMtx44((const f32(*)[4])state->projection)) {
        addError(&result, "projection matrix contains garbage/NaN");
    }

    u32 pnIdx = state->currentPnMtx;
    if (pnIdx < rainfall::gx::kPnmtx) {
        if (rainfall::dev::isGarbageMtx34(state->pnMtx[pnIdx].pos)) {
            addError(&result, "modelview matrix (pnMtx[%u].pos) contains garbage/NaN", pnIdx);
        }
    } else {
        addError(&result, "currentPnMtx=%u exceeds RF_MAX_PNMTX=%u", pnIdx, rainfall::gx::kPnmtx);
    }

    if (state->vpWidth <= 0 || state->vpHeight <= 0) {
        addWarning(&result, "viewport has zero/negative dimensions (%.1fx%.1f)",
                   state->vpWidth, state->vpHeight);
    }

    if (state->numTexGens > 8) {
        addError(&result, "numTexGens=%u exceeds maximum 8", state->numTexGens);
    }

    if (state->numChans > 4) {
        addError(&result, "numChans=%u exceeds maximum 4", state->numChans);
    }

    if ((u8)state->cullMode > 3) {
        addWarning(&result, "cullMode=%u is not a valid GXCullMode", (u8)state->cullMode);
    }

    for (int i = 0; i < 8; i++) {
        if (!state->textures[i].valid) continue;
        u16 w = state->textures[i].width;
        u16 h = state->textures[i].height;
        if (w != 0 && h != 0) {
            u16 wSwapped = (u16)((w >> 8) | (w << 8));
            u16 hSwapped = (u16)((h >> 8) | (h << 8));
            bool wIsPow2 = (w & (w - 1)) == 0;
            bool wSwappedIsPow2 = wSwapped > 0 && (wSwapped & (wSwapped - 1)) == 0;
            if (!wIsPow2 && wSwappedIsPow2 && wSwapped <= 1024 && w > 256) {
                addWarning(&result, "texture[%d].width=%u (0x%04X) looks like unswapped BE (swapped=%u)", i, w, w, wSwapped);
            }
        }
    }

    if (result.errorCount > 0) {
        rainfall::dev::statsRecordValidationError();
        for (u32 i = 0; i < result.errorCount; i++) {
            RF_LOG(rainfall::dev::LogCategory::Validate, rainfall::LogLevel::Error, "Draw #%u: %s", drawIndex, result.errors[i]);
        }
    }
    if (result.warningCount > 0) {
        rainfall::dev::statsRecordValidationWarning();
        for (u32 i = 0; i < result.warningCount; i++) {
            RF_LOG(rainfall::dev::LogCategory::Validate, rainfall::LogLevel::Warn, "Draw #%u: %s", drawIndex, result.warnings[i]);
        }
    }

    return result;
}

#endif
