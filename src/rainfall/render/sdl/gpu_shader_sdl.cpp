#include "rainfall/state/rf_snapshot.h"
#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/phase.h"
#include "rainfall/render/rf_host_alloc.h"
#include "rainfall/render/gpu/gpu_pipeline.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/common/shader_gen_hlsl.h"
#include "rainfall/render/common/shader_gen_common.h"
#include "rainfall/render/gpu/gpu_hash.h"
#include "rainfall/render/gpu/cache_io.h"
#include "rainfall/render/gpu/shader_cache_envelope.h"
#include "backend_sdlgpu_internal.h"
#include "gpu_track_sdl.h"
#include "rainfall/log.h"
#include "rainfall/dev/stats.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#if HAS_SDL3_GPU

#include <SDL3/SDL.h>

namespace rainfall::gpu {
static SDL_GPUDevice* s_device = nullptr;
} // namespace rainfall::gpu


namespace rainfall {
using HostString = std::basic_string<char, std::char_traits<char>, rainfall::HostAllocator<char> >;
} // namespace rainfall

namespace rainfall::gpu {
namespace {
struct GPUCachedShaderEntry {
    SDL_GPUShader* vs;
    SDL_GPUShader* fs;
    u32 numSamplers;
#if RAINFALL_DEV_MODE
    rainfall::HostString vsSource;
    rainfall::HostString fsSource;
#endif
};
}

static rainfall::shader::CacheEnvelope<GPUCachedShaderEntry> s_shaderCacheEnvelope;
static auto& s_shaderCache = s_shaderCacheEnvelope.cache();
static std::recursive_mutex s_shaderCacheMutex;
static std::atomic<u32> s_cacheHits(0);
static std::atomic<u32> s_cacheMisses(0);
static rainfall::HostString s_customVSSource;
static rainfall::HostString s_customFSSource;

static void injectCustomFragmentShader(std::string& fsSource, const char* customFSRaw) {
    if (!customFSRaw || !*customFSRaw) return;
#ifdef __APPLE__
    rainfall::shader::injectCustomFragment(fsSource, std::string(customFSRaw),
                                                      rainfall::shader::Lang::Msl);
#else
    rainfall::shader::injectCustomFragment(fsSource, std::string(customFSRaw),
                                                      rainfall::shader::Lang::Hlsl);
#endif
}
} // namespace rainfall::gpu


#include <vector>

namespace rainfall::gpu {
bool compileHLSLToBytecode(const char* source, const char* entrypoint, SDL_GPUShaderStage stage);
} // namespace rainfall::gpu

namespace rainfall::gpu {
static std::unordered_set<u64, std::hash<u64>, std::equal_to<u64>, rainfall::HostAllocator<u64>>
    s_savedConfigHashes;
static std::unordered_map<u64, rainfall::shader::Config> s_configByHash;
static std::mutex s_shaderDiskMutex;
} // namespace rainfall::gpu


namespace rainfall::shader {
inline constexpr u32 kConfigMagic = 0x53484346u;
} // namespace rainfall::shader

namespace rainfall::gpu {
static bool shaderConfigLogPath(char* out, size_t n) {
    const char* cacheDir = rainfall::gpu::getShaderCacheDir();
    if (!cacheDir || !cacheDir[0]) {
        if (n) out[0] = 0;
        return false;
    }
    snprintf(out, n, "%s/shader_configs_v%u.bin", cacheDir, (u32)rainfall::gpu::kCacheVersion);
    return true;
}

static void shaderConfigLogRecord(const void* record, void* user) {
    const rainfall::shader::Config* config = (const rainfall::shader::Config*)record;
    if (config->numTevStages == 0 || config->numTevStages > rainfall::shader::kMaxTevStages ||
        config->numTexGens > rainfall::shader::kMaxTexCoords || config->numIndStages > 4 ||
        config->numColorChans > 4) {
        return;
    }
    for (int i = 0; i < config->numTevStages; i++) {
        if (config->tevStages[i].rasSwapSel > 3 || config->tevStages[i].texSwapSel > 3)
            return;
    }
    std::unordered_map<u64, rainfall::shader::Config>* unique =
        (std::unordered_map<u64, rainfall::shader::Config>*)user;
    (*unique)[rainfall::shader::configHash(config)] = *config;
}
} // namespace rainfall::gpu


namespace rainfall::shader {
inline constexpr int kLogFlushThreshold = 64;
} // namespace rainfall::shader

namespace rainfall::gpu {
static std::vector<rainfall::shader::Config> s_pendingConfigs;

static void flushShaderConfigsLocked() {
    if (s_pendingConfigs.empty()) return;
    char path[600];
    if (shaderConfigLogPath(path, sizeof(path))) {
        rainfall::cache::logAppendMany(path, rainfall::shader::kConfigMagic, (u32)sizeof(rainfall::shader::Config),
                             s_pendingConfigs.data(), s_pendingConfigs.size());
    }
    s_pendingConfigs.clear();
}

static void saveShaderConfig(u64 hash, const rainfall::shader::Config* config) {
    char path[600];
    if (!shaderConfigLogPath(path, sizeof(path))) return;
    std::lock_guard<std::mutex> diskLock(s_shaderDiskMutex);
    s_configByHash[hash] = *config;
    if (!s_savedConfigHashes.insert(hash).second) return;

    s_pendingConfigs.push_back(*config);
    if (s_pendingConfigs.size() >= rainfall::shader::kLogFlushThreshold)
        flushShaderConfigsLocked();
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
void shaderInit(SDL_GPUDevice* device) {
    s_device = device;
    s_cacheHits = 0;
    s_cacheMisses = 0;
}


void switchShaderCacheSDL(u64 newSourceHash) {
    std::lock_guard<std::recursive_mutex> cacheLock(s_shaderCacheMutex);
    s_shaderCacheEnvelope.switchCache(newSourceHash);
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static void flushSrcKeysLocked();
} // namespace rainfall::gpu


namespace rainfall::gpu {
void shaderShutdown() {
    std::lock_guard<std::recursive_mutex> cacheLock(s_shaderCacheMutex);
    s_shaderCacheEnvelope.clear([](GPUCachedShaderEntry& entry) {
        if (entry.vs) SDL_ReleaseGPUShader(s_device, entry.vs);
        if (entry.fs) SDL_ReleaseGPUShader(s_device, entry.fs);
    });

    {
        std::lock_guard<std::mutex> diskLock(s_shaderDiskMutex);
        flushShaderConfigsLocked();
        flushSrcKeysLocked();
        s_savedConfigHashes.clear();
    }
    s_device = nullptr;
}

bool shaderGetOrCreate(u64 hash, const void* configPtr,
                          SDL_GPUShader** outVS, SDL_GPUShader** outFS,
                          u32* outNumSamplers);
} // namespace rainfall::gpu


namespace rainfall::gpu {
static std::vector<std::pair<u64, rainfall::shader::Config>> s_precompilePending;
static size_t s_precompileNext = 0;
static u64 s_precompileTicksAccum = 0;
static u32 s_precompileCompiled = 0;
static u32 s_precompileTotal = 0;
} // namespace rainfall::gpu


namespace rainfall::gpu {
void shaderPrecompileBegin() {
    char path[600];
    if (!shaderConfigLogPath(path, sizeof(path))) return;

    std::unordered_map<u64, shader::Config> unique;
    {
        std::lock_guard<std::mutex> diskLock(s_shaderDiskMutex);
        rainfall::cache::logLoad(path, shader::kConfigMagic, (u32)sizeof(shader::Config),
                       shaderConfigLogRecord, &unique);
        for (auto& pair : unique) {
            s_savedConfigHashes.insert(pair.first);
            s_configByHash[pair.first] = pair.second;
        }
    }

    s_precompilePending.clear();
    s_precompilePending.reserve(unique.size());
    for (auto& pair : unique) {
        s_precompilePending.push_back(pair);
    }
    s_precompileNext = 0;
    s_precompileTicksAccum = 0;
    s_precompileCompiled = 0;
    s_precompileTotal = (u32)s_precompilePending.size();

    rainfall::logging::info("sdl", "Precompile queued %u configs from cache",
            (u32)s_precompilePending.size());
}

u32 shaderPrecompileRemaining() {
    return (u32)(s_precompilePending.size() - s_precompileNext);
}

u32 shaderPrecompileTotal() {
    return s_precompileTotal;
}

void shaderPrecompileCancel() {
    s_precompilePending.clear();
    s_precompilePending.shrink_to_fit();
    s_precompileNext = 0;
}

u32 shaderPrecompileTakeBatch(u64* outHashes, void* outConfigs, u32 maxCount) {
    if (!outHashes || !outConfigs || maxCount == 0) return 0;

    shader::Config* configs = (shader::Config*)outConfigs;
    size_t total = s_precompilePending.size();
    u32 taken = 0;
    while (s_precompileNext < total && taken < maxCount) {
        auto& pair = s_precompilePending[s_precompileNext++];
        outHashes[taken] = pair.first;
        configs[taken] = pair.second;
        taken++;
    }

    if (total > 0 && s_precompileNext >= total) {
        s_precompilePending.clear();
        s_precompilePending.shrink_to_fit();
        s_precompileNext = 0;
    }
    return taken;
}

u32 shaderPrecompileStep(float budgetMs) {
    size_t total = s_precompilePending.size();
    if (s_precompileNext >= total) return 0;

    u64 start = SDL_GetPerformanceCounter();
    u64 freq = SDL_GetPerformanceFrequency();
    u64 budgetTicks = (budgetMs <= 0.0f)
        ? ~(u64)0
        : (u64)((double)budgetMs * 0.001 * (double)freq);

    while (s_precompileNext < total) {
        auto& pair = s_precompilePending[s_precompileNext];
        s_precompileNext++;
        SDL_GPUShader *vs, *fs;
        rainfall::gpu::shaderGetOrCreate(pair.first, &pair.second, &vs, &fs, nullptr);
        s_precompileCompiled++;
        if (SDL_GetPerformanceCounter() - start >= budgetTicks) break;
    }

    s_precompileTicksAccum += SDL_GetPerformanceCounter() - start;

    u32 remaining = (u32)(total - s_precompileNext);
    if (remaining == 0) {
        rainfall::logging::info("sdl", "Precompile finished: %u shaders in %.1f ms",
                s_precompileCompiled,
                (double)s_precompileTicksAccum * 1000.0 / (double)SDL_GetPerformanceFrequency());
        s_precompilePending.clear();
        s_precompilePending.shrink_to_fit();
        s_precompileNext = 0;
    }
    return remaining;
}

void shaderPrecompile() {
    rainfall::gpu::shaderPrecompileBegin();
    rainfall::gpu::shaderPrecompileStep(-1.0f);
}

void shaderPrecompileCustomHLSLSDL(const char* customVS, const char* customFS) {
    char path[600];
    if (!shaderConfigLogPath(path, sizeof(path))) return;

    std::unordered_map<u64, shader::Config> unique;
    {
        std::lock_guard<std::mutex> diskLock(s_shaderDiskMutex);
        rainfall::cache::logLoad(path, shader::kConfigMagic, (u32)sizeof(shader::Config),
                       shaderConfigLogRecord, &unique);
    }

    if (unique.empty()) return;

    std::string customVSStr = customVS ? customVS : "";
    std::string customFSStr = customFS ? customFS : "";

    for (auto& pair : unique) {
        int numSamplersInt = 0;
        std::string vsSource = rainfall::shadergen::vertexHLSL(pair.second);
        std::string fsSource = rainfall::shadergen::fragmentHLSL(pair.second, &numSamplersInt);
        if (!customVSStr.empty()) {
            size_t pos = vsSource.find("// INJECT_BEFORE_TRANSFORM");
            if (pos != std::string::npos) {
                vsSource.insert(pos + strlen("// INJECT_BEFORE_TRANSFORM"), "\n" + customVSStr + "\n");
            }
        }
        injectCustomFragmentShader(fsSource, customFSStr.c_str());

        rainfall::gpu::compileHLSLToBytecode(vsSource.c_str(), "main", SDL_GPU_SHADERSTAGE_VERTEX);
        rainfall::gpu::compileHLSLToBytecode(fsSource.c_str(), "main", SDL_GPU_SHADERSTAGE_FRAGMENT);
    }
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
inline constexpr u32 kMagic = 0x534b4331u;
} // namespace rainfall::gpu

namespace rainfall::shader {
struct SrcKeyRec {
    u64 mapKey;
    u64 vsSrcHash;
    u64 fsSrcHash;
    u32 numSamplers;
    u32 fsUBOs;
};
} // namespace rainfall::shader

namespace rainfall::gpu {
static std::unordered_map<u64, rainfall::shader::SrcKeyRec> s_srcKeys;
static bool s_srcKeysLoaded = false;

static void srcKeyPath(char* out, size_t n) {
    const char* dir = rainfall::gpu::getShaderCacheDir();
    if (!dir || !dir[0]) { out[0] = 0; return; }
    snprintf(out, n, "%s/shader_srckeys_v%u.bin", dir, (u32)rainfall::gpu::kCacheVersion);
}

static void srcKeyLogRecord(const void* record, void* user) {
    const rainfall::shader::SrcKeyRec* rec = (const rainfall::shader::SrcKeyRec*)record;
    if (rec->numSamplers > rainfall::shader::kMaxTexCoords + 2 || rec->fsUBOs == 0 || rec->fsUBOs > 4)
        return;
    std::unordered_map<u64, rainfall::shader::SrcKeyRec>* map =
        (std::unordered_map<u64, rainfall::shader::SrcKeyRec>*)user;
    (*map)[rec->mapKey] = *rec;
}

static void loadSrcKeysLocked() {
    if (s_srcKeysLoaded) return;
    s_srcKeysLoaded = true;
    char path[600];
    srcKeyPath(path, sizeof(path));
    if (!path[0]) return;
    rainfall::cache::logLoad(path, rainfall::gpu::kMagic, (u32)sizeof(rainfall::shader::SrcKeyRec), srcKeyLogRecord,
                   &s_srcKeys);
    rainfall::logging::info("sdl", "Loaded %u source-key mappings", (u32)s_srcKeys.size());
}

static std::vector<rainfall::shader::SrcKeyRec> s_pendingSrcKeys;

static void flushSrcKeysLocked() {
    if (s_pendingSrcKeys.empty()) return;
    char path[600];
    srcKeyPath(path, sizeof(path));
    if (path[0]) {
        rainfall::cache::logAppendMany(path, rainfall::gpu::kMagic, (u32)sizeof(rainfall::shader::SrcKeyRec),
                             s_pendingSrcKeys.data(), s_pendingSrcKeys.size());
    }
    s_pendingSrcKeys.clear();
}

static void saveSrcKeyLocked(const rainfall::shader::SrcKeyRec& rec) {
    s_pendingSrcKeys.push_back(rec);
    if (s_pendingSrcKeys.size() >= rainfall::shader::kLogFlushThreshold)
        flushSrcKeysLocked();
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
void shaderFlushCacheLogsSDL() {
    std::lock_guard<std::mutex> diskLock(s_shaderDiskMutex);
    flushShaderConfigsLocked();
    flushSrcKeysLocked();
}

bool shaderLookupConfigSDL(u64 hash, void* outConfig) {
    if (!outConfig) return false;
    std::lock_guard<std::mutex> diskLock(s_shaderDiskMutex);
    std::unordered_map<u64, shader::Config>::const_iterator it = s_configByHash.find(hash);
    if (it == s_configByHash.end()) return false;
    memcpy(outConfig, &it->second, sizeof(shader::Config));
    return true;
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static u64 srcMapKey(u64 configHash, u64 sourceHash) {
    u64 h = configHash ^ (sourceHash * 0x9e3779b97f4a7c15ULL);
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 29;
    return h;
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
u32 shaderSeedImportSDL(const char* seedDir) {
    if (!seedDir || !seedDir[0]) return 0;

    u32 merged = 0;

    char dstConfigs[600];
    if (shaderConfigLogPath(dstConfigs, sizeof(dstConfigs))) {
        char srcConfigs[700];
        snprintf(srcConfigs, sizeof(srcConfigs), "%s/shader_configs_v%u.bin", seedDir,
                 (u32)kCacheVersion);
        std::lock_guard<std::mutex> diskLock(s_shaderDiskMutex);
        flushShaderConfigsLocked();
        merged += rainfall::cache::logMerge(srcConfigs, dstConfigs, shader::kConfigMagic,
                                  (u32)sizeof(shader::Config));
    }

    char dstKeys[600];
    srcKeyPath(dstKeys, sizeof(dstKeys));
    if (dstKeys[0]) {
        char srcKeys[700];
        snprintf(srcKeys, sizeof(srcKeys), "%s/shader_srckeys_v%u.bin", seedDir,
                 (u32)kCacheVersion);
        std::lock_guard<std::mutex> diskLock(s_shaderDiskMutex);
        flushSrcKeysLocked();
        u32 keysMerged = rainfall::cache::logMerge(srcKeys, dstKeys, kMagic,
                                         (u32)sizeof(shader::SrcKeyRec));
        if (keysMerged > 0) {
            s_srcKeys.clear();
            s_srcKeysLoaded = false;
        }
        merged += keysMerged;
    }

    rainfall::logging::info("sdl", "Seed import merged %u records from %s", merged, seedDir);
    return merged;
}

SDL_GPUShader* compileShaderFromHLSLHashed(SDL_GPUDevice* device, const char* source,
                                                u64 srcHash, const char* entrypoint,
                                                SDL_GPUShaderStage stage, u32 numUniformBuffers,
                                                u32 numSamplers);
} // namespace rainfall::gpu


namespace rainfall::gpu {
static std::mutex s_shaderBuildMutex;
static std::condition_variable s_shaderBuildCv;
static std::unordered_set<u64> s_shaderBuilding;

namespace {
 struct BuildTicket {
    u64 hash;
    ~BuildTicket() {
        {
            std::lock_guard<std::mutex> buildLock(s_shaderBuildMutex);
            s_shaderBuilding.erase(hash);
        }
        s_shaderBuildCv.notify_all();
    }
}; 
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
bool shaderGetOrCreate(u64 hash, const void* configPtr,
                          SDL_GPUShader** outVS, SDL_GPUShader** outFS,
                          u32* outNumSamplers) {
    const shader::Config* config = (const shader::Config*)configPtr;

    std::string customVS;
    std::string customFS;
    u64 sourceHash = 0;
    {
        std::lock_guard<std::recursive_mutex> cacheLock(s_shaderCacheMutex);
        auto it = s_shaderCache.find(hash);
        if (it != s_shaderCache.end()) {
            *outVS = it->second.vs;
            *outFS = it->second.fs;
            if (outNumSamplers) *outNumSamplers = it->second.numSamplers;
            s_cacheHits++;
            return true;
        }
        if (!config) return false;
        customVS.assign(s_customVSSource.c_str(), s_customVSSource.size());
        customFS.assign(s_customFSSource.c_str(), s_customFSSource.size());
        sourceHash = s_shaderCacheEnvelope.currentSourceHash();
    }

    for (;;) {
        std::unique_lock<std::mutex> buildLock(s_shaderBuildMutex);
        if (s_shaderBuilding.insert(hash).second) break;
        s_shaderBuildCv.wait(buildLock);
        buildLock.unlock();

        std::lock_guard<std::recursive_mutex> cacheLock(s_shaderCacheMutex);
        auto it = s_shaderCache.find(hash);
        if (it != s_shaderCache.end()) {
            *outVS = it->second.vs;
            *outFS = it->second.fs;
            if (outNumSamplers) *outNumSamplers = it->second.numSamplers;
            s_cacheHits++;
            return true;
        }
    }
    BuildTicket buildTicket = {hash};

    auto publish = [&](SDL_GPUShader* vs, SDL_GPUShader* fs, u32 numSamplers,
                       const std::string* vsSrc, const std::string* fsSrc) -> bool {
        std::lock_guard<std::recursive_mutex> cacheLock(s_shaderCacheMutex);
        if (s_shaderCacheEnvelope.currentSourceHash() != sourceHash) {
            SDL_ReleaseGPUShader(s_device, vs);
            SDL_ReleaseGPUShader(s_device, fs);
            return false;
        }
        auto it = s_shaderCache.find(hash);
        if (it != s_shaderCache.end()) {
            SDL_ReleaseGPUShader(s_device, vs);
            SDL_ReleaseGPUShader(s_device, fs);
            *outVS = it->second.vs;
            *outFS = it->second.fs;
            if (outNumSamplers) *outNumSamplers = it->second.numSamplers;
            return true;
        }
        GPUCachedShaderEntry entry = {};
        entry.vs = vs;
        entry.fs = fs;
        entry.numSamplers = numSamplers;
#if RAINFALL_DEV_MODE
        if (vsSrc) entry.vsSource.assign(vsSrc->c_str(), vsSrc->size());
        if (fsSrc) entry.fsSource.assign(fsSrc->c_str(), fsSrc->size());
#else
        (void)vsSrc;
        (void)fsSrc;
#endif
        s_shaderCache[hash] = entry;
        *outVS = vs;
        *outFS = fs;
        if (outNumSamplers) *outNumSamplers = numSamplers;
        return true;
    };

    u64 mapKey = srcMapKey(hash, sourceHash);
    shader::SrcKeyRec srcKey = {};
    bool haveSrcKey = false;
    {
        std::lock_guard<std::mutex> diskLock(s_shaderDiskMutex);
        loadSrcKeysLocked();
        auto sk = s_srcKeys.find(mapKey);
        if (sk != s_srcKeys.end()) {
            srcKey = sk->second;
            haveSrcKey = true;
        }
    }

    u32 vsNumUniformBuffers = config->useBones ? 3 : 2;

    if (haveSrcKey) {
        SDL_GPUShader* cvs = rainfall::gpu::createShaderFromCachedSource(
            s_device, srcKey.vsSrcHash, "main", SDL_GPU_SHADERSTAGE_VERTEX,
            vsNumUniformBuffers, 0);
        SDL_GPUShader* cfs = nullptr;
        if (cvs) {
            cfs = rainfall::gpu::createShaderFromCachedSource(
                s_device, srcKey.fsSrcHash, "main", SDL_GPU_SHADERSTAGE_FRAGMENT,
                srcKey.fsUBOs, srcKey.numSamplers);
        }
        if (cvs && cfs) {
            return publish(cvs, cfs, srcKey.numSamplers, nullptr, nullptr);
        }
        {
            DeviceScopeLock lock;
            if (cvs) SDL_ReleaseGPUShader(s_device, cvs);
            if (cfs) SDL_ReleaseGPUShader(s_device, cfs);
        }
    }

    PhaseScope phaseScope(RF_PHASE_SHADER_COMPILE, "shader-compile");

    int numSamplersInt = 0;
    std::string vsSource = rainfall::shadergen::vertexHLSL(*config);
    std::string fsSource = rainfall::shadergen::fragmentHLSL(*config, &numSamplersInt);
    if (!customVS.empty()) {
        size_t pos = vsSource.find("// INJECT_BEFORE_TRANSFORM");
        if (pos != std::string::npos) {
            vsSource.insert(pos + strlen("// INJECT_BEFORE_TRANSFORM"), "\n" + customVS + "\n");
        }
    }
    injectCustomFragmentShader(fsSource, customFS.c_str());

    u32 numSamplers = (u32)numSamplersInt;

    u32 fsNumUniformBuffers = (config->texIndexedSampling != 0) ? 2 : 1;
    u64 vsSrcHash = rainfall::gpu::hashShaderSource(vsSource.c_str());
    u64 fsSrcHash = rainfall::gpu::hashShaderSource(fsSource.c_str());
    SDL_GPUShader* vs = rainfall::gpu::compileShaderFromHLSLHashed(s_device, vsSource.c_str(), vsSrcHash,
                                                        "main", SDL_GPU_SHADERSTAGE_VERTEX,
                                                        vsNumUniformBuffers, 0);
    SDL_GPUShader* fs = rainfall::gpu::compileShaderFromHLSLHashed(s_device, fsSource.c_str(), fsSrcHash,
                                                        "main", SDL_GPU_SHADERSTAGE_FRAGMENT,
                                                        fsNumUniformBuffers, numSamplers);

    if (!vs || !fs) {
        static std::atomic<int> s_failLog(0);
        if (s_failLog++ < 10) {
            rainfall::logging::error("sdl", "FAILED hash=%llx", (unsigned long long)hash);
            if (!vs) rainfall::logging::error("sdl", "VS FAILED:\n%s", vsSource.c_str());
            if (!fs) rainfall::logging::error("sdl", "FS FAILED:\n%s", fsSource.c_str());
        }
        if (vs) SDL_ReleaseGPUShader(s_device, vs);
        if (fs) SDL_ReleaseGPUShader(s_device, fs);
        return false;
    }

    shader::SrcKeyRec rec;
    rec.mapKey      = mapKey;
    rec.vsSrcHash   = vsSrcHash;
    rec.fsSrcHash   = fsSrcHash;
    rec.numSamplers = numSamplers;
    rec.fsUBOs      = fsNumUniformBuffers;
    {
        std::lock_guard<std::mutex> diskLock(s_shaderDiskMutex);
        auto existing = s_srcKeys.find(mapKey);
        if (existing == s_srcKeys.end() || existing->second.vsSrcHash != rec.vsSrcHash ||
            existing->second.fsSrcHash != rec.fsSrcHash ||
            existing->second.numSamplers != rec.numSamplers ||
            existing->second.fsUBOs != rec.fsUBOs) {
            s_srcKeys[mapKey] = rec;
            saveSrcKeyLocked(rec);
        }
    }

    saveShaderConfig(hash, config);
    s_cacheMisses++;
    rainfall::dev::statsRecordShaderCompile();
    return publish(vs, fs, numSamplers, &vsSource, &fsSource);
}
} // namespace rainfall::gpu


#if RAINFALL_DEV_MODE
namespace rainfall::dev {
int shaderGetCacheSize() {
    return (int)rainfall::gpu::s_shaderCache.size();
}

int shaderGetCacheEntries(u64* outHashes, int maxEntries) {
    int count = 0;
    for (auto& kv : rainfall::gpu::s_shaderCache) {
        if (count >= maxEntries) break;
        outHashes[count++] = kv.first;
    }
    return count;
}

const char* shaderGetVertexSource(u64 hash) {
    auto it = rainfall::gpu::s_shaderCache.find(hash);
    if (it == rainfall::gpu::s_shaderCache.end()) return nullptr;
    return it->second.vsSource.c_str();
}

const char* shaderGetFragmentSource(u64 hash) {
    auto it = rainfall::gpu::s_shaderCache.find(hash);
    if (it == rainfall::gpu::s_shaderCache.end()) return nullptr;
    return it->second.fsSource.c_str();
}

void shaderGetCacheStats(u32* hits, u32* misses) {
    if (hits) *hits = rainfall::gpu::s_cacheHits;
    if (misses) *misses = rainfall::gpu::s_cacheMisses;
}
} // namespace rainfall::dev

#endif

namespace rainfall::gpu {
void clearPipelineCache();

void switchPipelineCacheSDL(u64 newSourceHash);
} // namespace rainfall::gpu


namespace rainfall::gpu {
static std::mutex s_pendingCustomSourceMutex;
static bool s_pendingCustomSourceValid = false;
static std::string s_pendingCustomVSSource;
static std::string s_pendingCustomFSSource;
static u64 s_pendingCustomSourceHash = 0;
} // namespace rainfall::gpu


namespace rainfall::gpu {
void setCustomHLSLSourcesSDL(const char* vsSource, const char* fsSource) {
    RF_SNAP_HOST();
    std::string newVSSource = vsSource ? vsSource : "";
    std::string newFSSource = fsSource ? fsSource : "";

    std::string combined = newVSSource + "\n---VS-FS-SEPARATOR---\n" + newFSSource;
    u64 newHash = rainfall::hash::hashFnv1a(combined.c_str(), combined.length());

    std::lock_guard<std::mutex> lock(s_pendingCustomSourceMutex);
    s_pendingCustomVSSource = std::move(newVSSource);
    s_pendingCustomFSSource = std::move(newFSSource);
    s_pendingCustomSourceHash = newHash;
    s_pendingCustomSourceValid = true;
}

void applyPendingCustomHLSLSourcesSDL() {
    std::string newVSSource;
    std::string newFSSource;
    u64 newHash = 0;
    {
        std::lock_guard<std::mutex> lock(s_pendingCustomSourceMutex);
        if (!s_pendingCustomSourceValid) {
            return;
        }
        s_pendingCustomSourceValid = false;
        newVSSource = std::move(s_pendingCustomVSSource);
        newFSSource = std::move(s_pendingCustomFSSource);
        newHash = s_pendingCustomSourceHash;
        s_pendingCustomVSSource.clear();
        s_pendingCustomFSSource.clear();
    }

    std::lock_guard<std::recursive_mutex> cacheLock(s_shaderCacheMutex);
    if (newVSSource == s_customVSSource.c_str() && newFSSource == s_customFSSource.c_str()) {
        return;
    }

    rainfall::gpu::switchShaderCacheSDL(newHash);
    rainfall::gpu::switchPipelineCacheSDL(newHash);

    s_customVSSource.assign(newVSSource.c_str(), newVSSource.size());
    s_customFSSource.assign(newFSSource.c_str(), newFSSource.size());
}

void setCustomHLSLSourceSDL(const char* source) {
    rainfall::gpu::setCustomHLSLSourcesSDL(nullptr, source);
}
} // namespace rainfall::gpu


#endif
