#include "rainfall/render/rf/post_process.h"
#include "rainfall/render/backend.h"
#include "rainfall/log.h"
#include <string.h>
#include <stdio.h>

#if HAS_SDL3_GPU && RF_POST_PROCESSING
#include "rainfall/render/sdl/post_process_sdl3_internal.h"
#endif
#if HAS_OPENGL_BACKEND && RF_POST_PROCESSING
#include "rainfall/render/gl/post_process_gl_internal.h"
#endif

struct RFPPEffectSlot {
    bool occupied    = false;
    bool enabled     = true;
    u32  uniformSize = 0;
    u32  flags       = 0;
    alignas(16) u8 uniformData[RF_PP_MAX_UNIFORM_SIZE] = {};
    char debugName[64] = {};
};

static RFPPEffectSlot s_slots[RF_PP_MAX_EFFECTS];
static u32 s_activeCount = 0;

static inline bool isSDL3Backend(void) {
#if HAS_SDL3_GPU && RF_POST_PROCESSING
    return g_rfBackend && g_rfBackend->kind == RF_BACKEND_KIND_SDL3GPU;
#else
    return false;
#endif
}

static inline bool isGLBackend(void) {
#if HAS_OPENGL_BACKEND && RF_POST_PROCESSING
    return g_rfBackend && g_rfBackend->kind == RF_BACKEND_KIND_OPENGL;
#else
    return false;
#endif
}

static inline bool isBackendSupported(void) {
    return isSDL3Backend() || isGLBackend();
}

static inline RFPPEffectSlot* slotFromID(RFPostProcessEffectID id) {
    if (id == RF_PP_EFFECT_INVALID || id > RF_PP_MAX_EFFECTS) return nullptr;
    RFPPEffectSlot* slot = &s_slots[id - 1];
    return slot->occupied ? slot : nullptr;
}

static void recomputeActiveCount(void) {
    u32 count = 0;
    for (u32 i = 0; i < RF_PP_MAX_EFFECTS; i++) {
        if (s_slots[i].occupied && s_slots[i].enabled) count++;
    }
    s_activeCount = count;
}

void rainfall::postprocess::init(void) {
    memset(s_slots, 0, sizeof(s_slots));
    s_activeCount = 0;
}

void rainfall::postprocess::shutdown(void) {
    memset(s_slots, 0, sizeof(s_slots));
    s_activeCount = 0;
}

void rainfall::postprocess::beginFrame(void) {}

RFPostProcessEffectID rainfall::postprocess::registerEffect(
    const RFPostProcessEffectDesc* desc)
{
    if (!desc || !desc->hlslSource) return RF_PP_EFFECT_INVALID;
    if (!isBackendSupported()) return RF_PP_EFFECT_INVALID;

    if (desc->uniformDataSize > RF_PP_MAX_UNIFORM_SIZE) {
        RF_ERROR("postfx", "uniformDataSize %u exceeds max %u", desc->uniformDataSize,
                 RF_PP_MAX_UNIFORM_SIZE);
        return RF_PP_EFFECT_INVALID;
    }

    u32 idx = RF_PP_MAX_EFFECTS;
    for (u32 i = 0; i < RF_PP_MAX_EFFECTS; i++) {
        if (!s_slots[i].occupied) { idx = i; break; }
    }
    if (idx == RF_PP_MAX_EFFECTS) {
        RF_ERROR("postfx", "effect table full");
        return RF_PP_EFFECT_INVALID;
    }

    RFPPEffectSlot* slot = &s_slots[idx];
    slot->uniformSize = desc->uniformDataSize;
    slot->flags       = desc->flags;
    memset(slot->uniformData, 0, sizeof(slot->uniformData));
    if (desc->debugName)
        strncpy(slot->debugName, desc->debugName, sizeof(slot->debugName) - 1);

#if HAS_SDL3_GPU && RF_POST_PROCESSING
    if (isSDL3Backend()) {
        if (!rainfall::postprocess::sdl3RegisterEffect(idx, desc->hlslSource, desc->uniformDataSize, desc->flags)) {
            memset(slot, 0, sizeof(*slot));
            return RF_PP_EFFECT_INVALID;
        }
    }
#endif
#if HAS_OPENGL_BACKEND && RF_POST_PROCESSING
    if (isGLBackend()) {
        if (!rainfall::postprocess::glRegisterEffect(idx, desc->hlslSource, desc->uniformDataSize, desc->flags)) {
            memset(slot, 0, sizeof(*slot));
            return RF_PP_EFFECT_INVALID;
        }
    }
#endif

    slot->occupied = true;
    slot->enabled  = true;
    s_activeCount++;

    return (RFPostProcessEffectID)(idx + 1);
}

void rainfall::postprocess::unregisterEffect(RFPostProcessEffectID id) {
    RFPPEffectSlot* slot = slotFromID(id);
    if (!slot) return;

    u32 slotIdx = (u32)(slot - s_slots);
#if HAS_SDL3_GPU && RF_POST_PROCESSING
    if (isSDL3Backend()) {
        rainfall::postprocess::sdl3UnregisterEffect(slotIdx);
    }
#endif
#if HAS_OPENGL_BACKEND && RF_POST_PROCESSING
    if (isGLBackend()) {
        rainfall::postprocess::glUnregisterEffect(slotIdx);
    }
#endif

    bool wasActive = slot->enabled;
    memset(slot, 0, sizeof(*slot));
    if (wasActive) recomputeActiveCount();
}

void rainfall::postprocess::setEnabled(RFPostProcessEffectID id, bool enabled) {
    RFPPEffectSlot* slot = slotFromID(id);
    if (!slot || slot->enabled == enabled) return;
    slot->enabled = enabled;
    recomputeActiveCount();
}

bool rainfall::postprocess::isEnabled(RFPostProcessEffectID id) {
    const RFPPEffectSlot* slot = slotFromID(id);
    return slot ? slot->enabled : false;
}

void* rainfall::postprocess::effectGetUniforms(RFPostProcessEffectID id) {
    RFPPEffectSlot* slot = slotFromID(id);
    if (!slot || slot->uniformSize == 0) return nullptr;
    return slot->uniformData;
}

bool rainfall::postprocess::isActive(void) {
    return s_activeCount > 0;
}

bool rainfall::postprocess::needsDepth(void) {
    for (u32 i = 0; i < RF_PP_MAX_EFFECTS; i++) {
        if (s_slots[i].occupied && s_slots[i].enabled && (s_slots[i].flags & RF_PP_FLAG_NEEDS_DEPTH))
            return true;
    }
    return false;
}

void rainfall::postprocess::clearAll(void) {
#if HAS_SDL3_GPU && RF_POST_PROCESSING
    if (isSDL3Backend()) {
        for (u32 i = 0; i < RF_PP_MAX_EFFECTS; i++) {
            if (s_slots[i].occupied)
                rainfall::postprocess::sdl3UnregisterEffect(i);
        }
    }
#endif
#if HAS_OPENGL_BACKEND && RF_POST_PROCESSING
    if (isGLBackend()) {
        for (u32 i = 0; i < RF_PP_MAX_EFFECTS; i++) {
            if (s_slots[i].occupied)
                rainfall::postprocess::glUnregisterEffect(i);
        }
    }
#endif
    memset(s_slots, 0, sizeof(s_slots));
    s_activeCount = 0;
}

namespace rainfall::postprocess {
const u8* getSlotUniforms(u32 idx) {
    if (idx >= RF_PP_MAX_EFFECTS) return nullptr;
    return s_slots[idx].uniformData;
}

u32 getSlotUniformSize(u32 idx) {
    if (idx >= RF_PP_MAX_EFFECTS) return 0;
    return s_slots[idx].uniformSize;
}

bool slotIsActive(u32 idx) {
    if (idx >= RF_PP_MAX_EFFECTS) return false;
    return s_slots[idx].occupied && s_slots[idx].enabled;
}

u32 getActiveCount(void) {
    return s_activeCount;
}
} // namespace rainfall::postprocess


