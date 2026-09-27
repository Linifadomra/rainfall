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

u64 configHash(const RFShaderConfig* config) {
    if (!config) return 0;
    static constexpr size_t CACHE_SIZE = 4;
    static thread_local ConfigCacheEntry s_cache[CACHE_SIZE] = {};

    for (size_t i = 0; i < CACHE_SIZE; i++) {
        if (s_cache[i].valid && memcmp(config, &s_cache[i].config, sizeof(RFShaderConfig)) == 0) {
            if (i > 0) {
                ConfigCacheEntry hit = s_cache[i];
                for (size_t j = i; j > 0; j--) {
                    s_cache[j] = s_cache[j - 1];
                }
                s_cache[0] = hit;
            }
            return s_cache[0].hash;
        }
    }

    u64 h = rfHashBytes(config, sizeof(RFShaderConfig));

    for (size_t j = CACHE_SIZE - 1; j > 0; j--) {
        s_cache[j] = s_cache[j - 1];
    }
    s_cache[0].config = *config;
    s_cache[0].hash = h;
    s_cache[0].valid = true;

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
