#include "rainfall/render/gx_internal/shader.h"

#include <string.h>

static u64 rfHashBytes(const void* data, size_t len) {
    const u8* bytes = (const u8*)data;
    u64 hash = 0xcbf29ce484222325ULL;
    const size_t chunks = len >> 3;
    for (size_t i = 0; i < chunks; i++) {
        u64 chunk;
        memcpy(&chunk, bytes + (i << 3), sizeof(chunk));
        hash ^= chunk;
        hash *= 0x100000001b3ULL;
    }
    const size_t tail = len & 7u;
    if (tail) {
        u64 chunk = 0;
        memcpy(&chunk, bytes + (chunks << 3), tail);
        hash ^= chunk;
        hash *= 0x100000001b3ULL;
    }
    return hash;
}

namespace rainfall::shader {

struct ConfigCacheEntry {
    RFShaderConfig config;
    u64 hash;
    bool valid;
};

static constexpr u32 kConfigCacheSize = 4;

struct ConfigCache {
    ConfigCacheEntry entries[kConfigCacheSize];
    u32 last;
    u32 next;
};

u64 configHash(const RFShaderConfig* config) {
    if (!config) return 0;
    static thread_local ConfigCache s_cacheStore = {};
    ConfigCache& cache = s_cacheStore;

    for (u32 n = 0; n < kConfigCacheSize; n++) {
        const u32 i = (cache.last + n) & (kConfigCacheSize - 1);
        ConfigCacheEntry& e = cache.entries[i];
        if (e.valid && e.config.numTevStages == config->numTevStages &&
            memcmp(config, &e.config, sizeof(RFShaderConfig)) == 0) {
            cache.last = i;
            return e.hash;
        }
    }

    u64 h = rfHashBytes(config, sizeof(RFShaderConfig));

    const u32 slot = cache.next;
    cache.next = (slot + 1) & (kConfigCacheSize - 1);
    cache.entries[slot].config = *config;
    cache.entries[slot].hash = h;
    cache.entries[slot].valid = true;
    cache.last = slot;

    return h;
}

int countTexSamplers(const RFShaderConfig* config) {
    if (!config) return 0;
    int maxSlot = -1;
    for (int i = 0; i < config->numTevStages; i++) {
        u8 id = config->tevStages[i].texMapId;
        if (id != 0xFF && id < 8 && (int)id > maxSlot) maxSlot = id;
    }
    for (int i = 0; i < config->numIndStages; i++) {
        u8 id = config->indStages[i].texMapId;
        if (id < 8 && (int)id > maxSlot) maxSlot = id;
    }
    return maxSlot + 1;
}

}
