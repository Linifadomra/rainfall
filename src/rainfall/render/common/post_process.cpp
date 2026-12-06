#include "rainfall/render/rf/post_process.h"
#include "rainfall/render/backend.h"
#include "rainfall/log.h"
#include <cstring>
#include <cstdio>

#if HAS_SDL3_GPU && RF_POST_PROCESSING
#include "rainfall/render/sdl/post_process_sdl3_internal.h"
#endif
#if HAS_OPENGL_BACKEND && RF_POST_PROCESSING
#include "rainfall/render/gl/post_process_gl_internal.h"
#endif

namespace rainfall::postprocess {
struct EffectSlot {
    bool occupied    = false;
    bool enabled     = true;
    u32  uniformSize = 0;
    u32  flags       = 0;
    alignas(16) u8 uniformData[rainfall::postprocess::kMaxUniformSize] = {};
    char debugName[64] = {};
};
} // namespace rainfall::postprocess

namespace rainfall::postprocess {
static rainfall::postprocess::EffectSlot s_slots[rainfall::postprocess::kMaxEffects];
static u32 s_activeCount = 0;

static inline bool isSDL3Backend() {
#if HAS_SDL3_GPU && RF_POST_PROCESSING
    return g_rfBackend && g_rfBackend->kind == rainfall::backend::Kind::Sdl3gpu;
#else
    return false;
#endif
}

static inline bool isGLBackend() {
#if HAS_OPENGL_BACKEND && RF_POST_PROCESSING
    return g_rfBackend && g_rfBackend->kind == rainfall::backend::Kind::Opengl;
#else
    return false;
#endif
}

static inline bool isBackendSupported() {
    return isSDL3Backend() || isGLBackend();
}

static inline rainfall::postprocess::EffectSlot* slotFromID(rainfall::postprocess::EffectID id) {
    if (id == rainfall::postprocess::kEffectInvalid || id > rainfall::postprocess::kMaxEffects) return nullptr;
    rainfall::postprocess::EffectSlot* slot = &s_slots[id - 1];
    return slot->occupied ? slot : nullptr;
}

static void recomputeActiveCount() {
    u32 count = 0;
    for (u32 i = 0; i < rainfall::postprocess::kMaxEffects; i++) {
        if (s_slots[i].occupied && s_slots[i].enabled) count++;
    }
    s_activeCount = count;
}
} // namespace rainfall::postprocess


void rainfall::postprocess::init() {
    memset(s_slots, 0, sizeof(s_slots));
    s_activeCount = 0;
}

void rainfall::postprocess::shutdown() {
    memset(s_slots, 0, sizeof(s_slots));
    s_activeCount = 0;
}

void rainfall::postprocess::beginFrame() {}

rainfall::postprocess::EffectID rainfall::postprocess::registerEffect(
                                                                      const rainfall::postprocess::EffectDesc* desc)
{
    if (!desc || !desc->hlslSource) return rainfall::postprocess::kEffectInvalid;
    if (!isBackendSupported()) return rainfall::postprocess::kEffectInvalid;

    if (desc->uniformDataSize > rainfall::postprocess::kMaxUniformSize) {
        rainfall::logging::error("postfx", "uniformDataSize %u exceeds max %u", desc->uniformDataSize,
                 rainfall::postprocess::kMaxUniformSize);
        return rainfall::postprocess::kEffectInvalid;
    }

    u32 idx = rainfall::postprocess::kMaxEffects;
    for (u32 i = 0; i < rainfall::postprocess::kMaxEffects; i++) {
        if (!s_slots[i].occupied) { idx = i; break; }
    }
    if (idx == rainfall::postprocess::kMaxEffects) {
        rainfall::logging::error("postfx", "effect table full");
        return rainfall::postprocess::kEffectInvalid;
    }

    rainfall::postprocess::EffectSlot* slot = &s_slots[idx];
    slot->uniformSize = desc->uniformDataSize;
    slot->flags       = desc->flags;
    memset(slot->uniformData, 0, sizeof(slot->uniformData));
    if (desc->debugName)
        strncpy(slot->debugName, desc->debugName, sizeof(slot->debugName) - 1);

#if HAS_SDL3_GPU && RF_POST_PROCESSING
    if (isSDL3Backend()) {
        if (!rainfall::postprocess::sdl3RegisterEffect(idx, desc->hlslSource, desc->uniformDataSize, desc->flags)) {
            memset(slot, 0, sizeof(*slot));
            return rainfall::postprocess::kEffectInvalid;
        }
    }
#endif
#if HAS_OPENGL_BACKEND && RF_POST_PROCESSING
    if (isGLBackend()) {
        if (!rainfall::postprocess::glRegisterEffect(idx, desc->hlslSource, desc->uniformDataSize, desc->flags)) {
            memset(slot, 0, sizeof(*slot));
            return rainfall::postprocess::kEffectInvalid;
        }
    }
#endif

    slot->occupied = true;
    slot->enabled  = true;
    s_activeCount++;

    return (rainfall::postprocess::EffectID)(idx + 1);
}

void rainfall::postprocess::unregisterEffect(rainfall::postprocess::EffectID id) {
    rainfall::postprocess::EffectSlot* slot = slotFromID(id);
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

void rainfall::postprocess::setEnabled(rainfall::postprocess::EffectID id, bool enabled) {
    rainfall::postprocess::EffectSlot* slot = slotFromID(id);
    if (!slot || slot->enabled == enabled) return;
    slot->enabled = enabled;
    recomputeActiveCount();
}

bool rainfall::postprocess::isEnabled(rainfall::postprocess::EffectID id) {
    const rainfall::postprocess::EffectSlot* slot = slotFromID(id);
    return slot ? slot->enabled : false;
}

void* rainfall::postprocess::effectGetUniforms(rainfall::postprocess::EffectID id) {
    rainfall::postprocess::EffectSlot* slot = slotFromID(id);
    if (!slot || slot->uniformSize == 0) return nullptr;
    return slot->uniformData;
}

bool rainfall::postprocess::isActive() {
    return s_activeCount > 0;
}

bool rainfall::postprocess::needsDepth() {
    for (u32 i = 0; i < rainfall::postprocess::kMaxEffects; i++) {
        if (s_slots[i].occupied && s_slots[i].enabled && (s_slots[i].flags & rainfall::postprocess::kFlagNeedsDepth))
            return true;
    }
    return false;
}

void rainfall::postprocess::clearAll() {
#if HAS_SDL3_GPU && RF_POST_PROCESSING
    if (isSDL3Backend()) {
        for (u32 i = 0; i < rainfall::postprocess::kMaxEffects; i++) {
            if (s_slots[i].occupied)
                rainfall::postprocess::sdl3UnregisterEffect(i);
        }
    }
#endif
#if HAS_OPENGL_BACKEND && RF_POST_PROCESSING
    if (isGLBackend()) {
        for (u32 i = 0; i < rainfall::postprocess::kMaxEffects; i++) {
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
    if (idx >= kMaxEffects) return nullptr;
    return s_slots[idx].uniformData;
}

u32 getSlotUniformSize(u32 idx) {
    if (idx >= kMaxEffects) return 0;
    return s_slots[idx].uniformSize;
}

bool slotIsActive(u32 idx) {
    if (idx >= kMaxEffects) return false;
    return s_slots[idx].occupied && s_slots[idx].enabled;
}

u32 getActiveCount() {
    return s_activeCount;
}
} // namespace rainfall::postprocess


