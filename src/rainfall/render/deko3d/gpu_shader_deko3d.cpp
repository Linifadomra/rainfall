#include "rainfall/render/backend.h"
#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/common/shader_gen_glsl.h"
#include "backend_deko3d.h"
#include "backend_deko3d_internal.h"
#include "deko3d_context.h"

#include "compiler_iface.h"

#include <switch.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <sys/stat.h>
#include <unordered_map>
#include <vector>

namespace rainfall::gpu {
void switchShaderCacheDeko3d(u64 newSourceHash);
void switchPipelineCacheDeko3d(u64 newSourceHash);
} // namespace rainfall::gpu

namespace rainfall::deko {
inline constexpr u32 kCacheMagic = 0x31434b44u;
} // namespace rainfall::deko


namespace {

struct GPUCachedShaderEntry {
    DkShader vs;
    DkShader fs;
    u32 numSamplers;
};

struct Deko3dShaderSrcKeyRec {
    u64 mapKey;
    u64 vsSrcHash;
    u64 fsSrcHash;
    u32 numSamplers;
    u32 reserved;
};

struct Deko3dDkshBlob {
    u64 srcHash = 0;
    u32 stage = 0;
    std::vector<u8> data;
};

static std::unordered_map<u64, GPUCachedShaderEntry> s_shaderCache;
static std::unordered_map<u64, std::unordered_map<u64, GPUCachedShaderEntry>> s_multiShaderCaches;
static u64 s_currentShaderSourceHash = 0;
static std::string s_customVSSource;
static std::string s_customFSSource;

static char s_shaderCacheDir[512] = "";
static std::unordered_map<u64, Deko3dDkshBlob> s_dkshBlobs; /* blobKey -> DKSH */
static std::unordered_map<u64, Deko3dShaderSrcKeyRec> s_srcKeys;
static bool s_diskCacheLoaded = false;
static bool s_diskCacheDirty = false;
static u32 s_diskCacheHits = 0;
static u32 s_diskCacheMisses = 0;

static Mutex s_diskCacheMutex;
static bool s_diskCacheMutexReady = false;

constexpr u64 kDiskCacheFlushIntervalNs = 10ull * 1000ull * 1000ull * 1000ull;
static Thread s_flushThread;
static Mutex s_flushThreadMutex;
static CondVar s_flushThreadCond;
static bool s_flushThreadReady = false;
static bool s_flushThreadStop = false;

static const rainfall::shadergen::Options kDekoShaderGenOptions = {
    "#version 460\n",
    true,
    rainfall::shadergen::kMaxDrawInstances,
    false,
};

/* UAM-NX / nv50_ir uses deep STL recursion; compile on a large-stack thread. */
constexpr u32 kCompileThreadStackSize = 8u * 1024u * 1024u;
static Thread s_compileThread;
static bool s_compileThreadReady = false;
static bool s_compileThreadInitAttempted = false;

static Mutex s_compileJobMutex;
static CondVar s_compileJobCond;
static bool s_compileJobPending = false;
static bool s_compileJobDone = false;
static bool s_asyncShaderCompileInFlight = false;
static u64 s_asyncShaderCompileHash = 0;

enum class Deko3dCompileJobType : u8 {
    CompileStage = 0,
    ShaderGetOrCreate = 1,
};

struct Deko3dCompileJob {
    Deko3dCompileJobType type = Deko3dCompileJobType::CompileStage;
    pipeline_stage stage = pipeline_stage_vertex;
    std::string glslOwned;
    const char* glsl = nullptr;
    DkMemBlock codeMemBlock = nullptr;
    uint32_t* codeMemOffset = nullptr;
    DkShader* outShader = nullptr;
    u64 shaderHash = 0;
    rainfall::shader::Config shaderConfig = {};
    bool hasShaderConfig = false;
    DkShader outVS = {};
    DkShader outFS = {};
    u32 outNumSamplers = 0;
    bool success = false;
};

static Deko3dCompileJob s_compileJob = {};

static void ensureCacheDirExists() {
    if (!s_shaderCacheDir[0]) {
        return;
    }

    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", s_shaderCacheDir);

    char* start = tmp;
    char* colon = strchr(tmp, ':');
    if (colon) {
        start = colon + 1;
    }
    if (*start == '/' || *start == '\\') {
        start++;
    }

    for (char* p = start; *p; ++p) {
        if (*p == '/' || *p == '\\') {
            const char saved = *p;
            *p = '\0';
            mkdir(tmp, 0755);
            *p = saved;
        }
    }
    mkdir(tmp, 0755);
}

static void diskCachePath(char* out, size_t outSize) {
    if (!s_shaderCacheDir[0]) {
        out[0] = 0;
        return;
    }
    snprintf(out, outSize, "%s/deko3d_shader_cache_v%u.bin", s_shaderCacheDir,
             (u32)rainfall::gpu::kCacheVersion);
}

static u64 srcMapKey(u64 configHash) {
    u64 h = configHash ^ (s_currentShaderSourceHash * 0x9e3779b97f4a7c15ULL);
    h ^= (u64)rainfall::gpu::kCacheVersion * 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 29;
    return h;
}

static u64 blobKey(u64 srcHash, pipeline_stage stage) {
    return srcHash ^ (0x9e3779b97f4a7c15ULL * (static_cast<u64>(stage) + 1u));
}

static bool readExact(FILE* fp, void* dst, size_t n) {
    return fread(dst, 1, n, fp) == n;
}

static bool writeExact(FILE* fp, const void* src, size_t n) {
    return fwrite(src, 1, n, fp) == n;
}

static void ensureDiskCacheMutex() {
    if (s_diskCacheMutexReady) {
        return;
    }
    mutexInit(&s_diskCacheMutex);
    s_diskCacheMutexReady = true;
}

static void clearDiskCacheMemoryUnlocked() {
    s_dkshBlobs.clear();
    s_srcKeys.clear();
    s_diskCacheLoaded = false;
    s_diskCacheDirty = false;
}

static void clearDiskCacheMemory() {
    ensureDiskCacheMutex();
    mutexLock(&s_diskCacheMutex);
    clearDiskCacheMemoryUnlocked();
    mutexUnlock(&s_diskCacheMutex);
}

static void loadDiskCacheUnlocked() {
    if (s_diskCacheLoaded) {
        return;
    }
    s_diskCacheLoaded = true;
    s_dkshBlobs.clear();
    s_srcKeys.clear();
    s_diskCacheDirty = false;

    char path[600];
    diskCachePath(path, sizeof(path));
    if (!path[0]) {
        return;
    }

    FILE* fp = fopen(path, "rb");
    if (!fp) {
        return;
    }

    u32 header[4];
    if (!readExact(fp, header, sizeof(header)) ||
        header[0] != rainfall::deko::kCacheMagic ||
        header[1] != (u32)rainfall::gpu::kCacheVersion) {
        fclose(fp);
        fprintf(stderr, "[deko3d shader] ignoring incompatible cache file\n");
        fflush(stderr);
        return;
    }

    const u32 blobCount = header[2];
    const u32 keyCount = header[3];

    for (u32 i = 0; i < blobCount; i++) {
        u64 srcHash = 0;
        u32 stage = 0;
        u32 size = 0;
        if (!readExact(fp, &srcHash, sizeof(srcHash)) ||
            !readExact(fp, &stage, sizeof(stage)) ||
            !readExact(fp, &size, sizeof(size)) ||
            size == 0 || size > (32u * 1024u * 1024u)) {
            clearDiskCacheMemoryUnlocked();
            s_diskCacheLoaded = true;
            fclose(fp);
            fprintf(stderr, "[deko3d shader] corrupt cache blob header\n");
            fflush(stderr);
            return;
        }

        Deko3dDkshBlob blob;
        blob.srcHash = srcHash;
        blob.stage = stage;
        blob.data.resize(size);
        if (!readExact(fp, blob.data.data(), size)) {
            clearDiskCacheMemoryUnlocked();
            s_diskCacheLoaded = true;
            fclose(fp);
            fprintf(stderr, "[deko3d shader] corrupt cache blob data\n");
            fflush(stderr);
            return;
        }
        s_dkshBlobs[blobKey(srcHash, static_cast<pipeline_stage>(stage))] = std::move(blob);
    }

    for (u32 i = 0; i < keyCount; i++) {
        Deko3dShaderSrcKeyRec rec = {};
        if (!readExact(fp, &rec, sizeof(rec))) {
            clearDiskCacheMemoryUnlocked();
            s_diskCacheLoaded = true;
            fclose(fp);
            fprintf(stderr, "[deko3d shader] corrupt cache key table\n");
            fflush(stderr);
            return;
        }
        s_srcKeys[rec.mapKey] = rec;
    }

    fclose(fp);
    fprintf(stderr,
            "[deko3d shader] loaded disk cache: %u blobs, %u pipeline keys\n",
            (u32)s_dkshBlobs.size(), (u32)s_srcKeys.size());
    fflush(stderr);
}

static void loadDiskCache() {
    ensureDiskCacheMutex();
    mutexLock(&s_diskCacheMutex);
    loadDiskCacheUnlocked();
    mutexUnlock(&s_diskCacheMutex);
}

static void flushDiskCacheSync(bool quiet) {
    ensureDiskCacheMutex();
    mutexLock(&s_diskCacheMutex);
    if (!s_shaderCacheDir[0]) {
        mutexUnlock(&s_diskCacheMutex);
        if (!quiet) {
            fprintf(stderr, "[deko3d shader] flush skipped: no cache dir\n");
            fflush(stderr);
        }
        return;
    }
    if (!s_diskCacheDirty) {
        mutexUnlock(&s_diskCacheMutex);
        return;
    }

    std::unordered_map<u64, Deko3dDkshBlob> blobs = s_dkshBlobs;
    std::unordered_map<u64, Deko3dShaderSrcKeyRec> keys = s_srcKeys;
    char cacheDir[512];
    snprintf(cacheDir, sizeof(cacheDir), "%s", s_shaderCacheDir);
    s_diskCacheDirty = false;
    mutexUnlock(&s_diskCacheMutex);

    ensureCacheDirExists();

    char path[600];
    char tmpPath[620];
    snprintf(path, sizeof(path), "%s/deko3d_shader_cache_v%u.bin", cacheDir,
             (u32)rainfall::gpu::kCacheVersion);
    snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", path);

    fprintf(stderr, "[deko3d shader] writing cache %s (%u blobs, %u keys)\n",
            path, (u32)blobs.size(), (u32)keys.size());
    fflush(stderr);

    FILE* fp = fopen(tmpPath, "wb");
    if (!fp) {
        fprintf(stderr, "[deko3d shader] failed to write cache tmp %s (errno=%d)\n",
                tmpPath, errno);
        fflush(stderr);
        ensureDiskCacheMutex();
        mutexLock(&s_diskCacheMutex);
        s_diskCacheDirty = true;
        mutexUnlock(&s_diskCacheMutex);
        return;
    }

    u32 header[4] = {
        rainfall::deko::kCacheMagic,
        (u32)rainfall::gpu::kCacheVersion,
        (u32)blobs.size(),
        (u32)keys.size(),
    };
    bool ok = writeExact(fp, header, sizeof(header));
    if (ok) {
        for (const auto& kv : blobs) {
            const Deko3dDkshBlob& blob = kv.second;
            const u32 size = (u32)blob.data.size();
            if (!writeExact(fp, &blob.srcHash, sizeof(blob.srcHash)) ||
                !writeExact(fp, &blob.stage, sizeof(blob.stage)) ||
                !writeExact(fp, &size, sizeof(size)) ||
                !writeExact(fp, blob.data.data(), size)) {
                ok = false;
                break;
            }
        }
    }
    if (ok) {
        for (const auto& kv : keys) {
            if (!writeExact(fp, &kv.second, sizeof(kv.second))) {
                ok = false;
                break;
            }
        }
    }

    fclose(fp);
    if (!ok) {
        remove(tmpPath);
        ensureDiskCacheMutex();
        mutexLock(&s_diskCacheMutex);
        s_diskCacheDirty = true;
        mutexUnlock(&s_diskCacheMutex);
        fprintf(stderr, "[deko3d shader] cache write failed, will retry\n");
        fflush(stderr);
        return;
    }

    remove(path);
    if (rename(tmpPath, path) != 0) {
        fprintf(stderr, "[deko3d shader] failed to replace cache file %s (errno=%d)\n",
                path, errno);
        remove(tmpPath);
        ensureDiskCacheMutex();
        mutexLock(&s_diskCacheMutex);
        s_diskCacheDirty = true;
        mutexUnlock(&s_diskCacheMutex);
        return;
    }

    fprintf(stderr, "[deko3d shader] saved disk cache: %u blobs, %u keys\n",
            (u32)blobs.size(), (u32)keys.size());
    fflush(stderr);
}

static void diskCacheFlushThreadEntry(void* /*arg*/) {
    fprintf(stderr, "[deko3d shader] cache flush thread started (interval=10s)\n");
    fflush(stderr);

    mutexLock(&s_flushThreadMutex);
    while (!s_flushThreadStop) {
        condvarWaitTimeout(&s_flushThreadCond, &s_flushThreadMutex, kDiskCacheFlushIntervalNs);
        if (s_flushThreadStop) {
            break;
        }
        mutexUnlock(&s_flushThreadMutex);
        flushDiskCacheSync(true);
        mutexLock(&s_flushThreadMutex);
    }
    mutexUnlock(&s_flushThreadMutex);

    /* Final write so a clean stop does not lose the last dirty window. */
    flushDiskCacheSync(false);
    fprintf(stderr, "[deko3d shader] cache flush thread exiting\n");
    fflush(stderr);
}

static void stopDiskCacheFlushThread() {
    if (!s_flushThreadReady) {
        return;
    }
    mutexLock(&s_flushThreadMutex);
    s_flushThreadStop = true;
    condvarWakeOne(&s_flushThreadCond);
    mutexUnlock(&s_flushThreadMutex);
    threadWaitForExit(&s_flushThread);
    threadClose(&s_flushThread);
    s_flushThreadReady = false;
}

static void startDiskCacheFlushThread() {
    if (s_flushThreadReady) {
        return;
    }

    ensureDiskCacheMutex();
    static bool s_flushSyncInited = false;
    if (!s_flushSyncInited) {
        mutexInit(&s_flushThreadMutex);
        condvarInit(&s_flushThreadCond);
        s_flushSyncInited = true;
    }
    s_flushThreadStop = false;

    Result rc = threadCreate(&s_flushThread,
                             diskCacheFlushThreadEntry,
                             nullptr,
                             nullptr,
                             64u * 1024u,
                             0x2C,
                             -2);
    if (R_FAILED(rc)) {
        fprintf(stderr, "[deko3d] failed to create shader cache flush thread: 0x%x\n", rc);
        return;
    }
    rc = threadStart(&s_flushThread);
    if (R_FAILED(rc)) {
        fprintf(stderr, "[deko3d] failed to start shader cache flush thread: 0x%x\n", rc);
        threadClose(&s_flushThread);
        return;
    }
    s_flushThreadReady = true;
}

static bool findCachedDkshCopy(u64 srcHash, pipeline_stage stage, std::vector<u8>* out) {
    ensureDiskCacheMutex();
    mutexLock(&s_diskCacheMutex);
    loadDiskCacheUnlocked();
    auto it = s_dkshBlobs.find(blobKey(srcHash, stage));
    if (it == s_dkshBlobs.end() || it->second.data.empty()) {
        mutexUnlock(&s_diskCacheMutex);
        return false;
    }
    *out = it->second.data;
    mutexUnlock(&s_diskCacheMutex);
    return true;
}

static void storeCachedDksh(u64 srcHash, pipeline_stage stage, const void* data, size_t size) {
    if (!data || size == 0) {
        return;
    }
    ensureDiskCacheMutex();
    mutexLock(&s_diskCacheMutex);
    loadDiskCacheUnlocked();
    const u64 key = blobKey(srcHash, stage);
    auto it = s_dkshBlobs.find(key);
    if (it != s_dkshBlobs.end() && it->second.data.size() == size &&
        memcmp(it->second.data.data(), data, size) == 0) {
        mutexUnlock(&s_diskCacheMutex);
        return;
    }

    Deko3dDkshBlob blob;
    blob.srcHash = srcHash;
    blob.stage = static_cast<u32>(stage);
    blob.data.assign(static_cast<const u8*>(data), static_cast<const u8*>(data) + size);
    s_dkshBlobs[key] = std::move(blob);
    s_diskCacheDirty = true;
    mutexUnlock(&s_diskCacheMutex);
}

static void storeSrcKey(const Deko3dShaderSrcKeyRec& rec) {
    ensureDiskCacheMutex();
    mutexLock(&s_diskCacheMutex);
    loadDiskCacheUnlocked();
    auto existing = s_srcKeys.find(rec.mapKey);
    if (existing != s_srcKeys.end() &&
        existing->second.vsSrcHash == rec.vsSrcHash &&
        existing->second.fsSrcHash == rec.fsSrcHash &&
        existing->second.numSamplers == rec.numSamplers) {
        mutexUnlock(&s_diskCacheMutex);
        return;
    }
    s_srcKeys[rec.mapKey] = rec;
    s_diskCacheDirty = true;
    mutexUnlock(&s_diskCacheMutex);
}

static bool deko3dInstallDksh(DkMemBlock codeMemBlock,
                              uint32_t* codeMemOffset,
                              DkShader* outShader,
                              const void* dkshData,
                              size_t dkshSize) {
    if (!outShader || !codeMemOffset || !dkshData || dkshSize == 0) {
        return false;
    }
    if (!codeMemBlock) {
        fprintf(stderr, "[deko3d] shader code memory is not initialized\n");
        return false;
    }

    const uint32_t codeOffset = *codeMemOffset;
    const uint32_t alignedSize =
        (static_cast<uint32_t>(dkshSize) + DK_SHADER_CODE_ALIGNMENT - 1) &
        ~(DK_SHADER_CODE_ALIGNMENT - 1);
    if (codeOffset + alignedSize > dkMemBlockGetSize(codeMemBlock)) {
        fprintf(stderr, "[deko3d] shader code memory exhausted\n");
        return false;
    }

    memcpy(static_cast<uint8_t*>(dkMemBlockGetCpuAddr(codeMemBlock)) + codeOffset,
           dkshData,
           dkshSize);
    dkMemBlockFlushCpuCache(codeMemBlock, codeOffset, static_cast<u32>(dkshSize));
    *codeMemOffset = codeOffset + alignedSize;

    DkShaderMaker shaderMaker;
    dkShaderMakerDefaults(&shaderMaker, codeMemBlock, codeOffset);
    dkShaderInitialize(outShader, &shaderMaker);
    return dkShaderIsValid(outShader);
}

static bool deko3dLoadShaderFromCache(DkMemBlock codeMemBlock,
                                      uint32_t* codeMemOffset,
                                      DkShader* outShader,
                                      pipeline_stage stage,
                                      u64 srcHash) {
    std::vector<u8> dksh;
    if (!findCachedDkshCopy(srcHash, stage, &dksh)) {
        return false;
    }

    const bool ok = deko3dInstallDksh(codeMemBlock, codeMemOffset, outShader,
                                      dksh.data(), dksh.size());
    if (ok) {
        s_diskCacheHits++;
    }
    return ok;
}

static bool deko3dCompileShaderToDkImpl(DkMemBlock codeMemBlock,
                                        uint32_t* codeMemOffset,
                                        DkShader* outShader,
                                        pipeline_stage stage,
                                        const char* glsl) {
    if (!outShader || !codeMemOffset || !glsl) {
        return false;
    }

    const u64 srcHash = rainfall::shadergen::fnv1aHashBytes(glsl, strlen(glsl));
    if (deko3dLoadShaderFromCache(codeMemBlock, codeMemOffset, outShader, stage, srcHash)) {
        return true;
    }

    s_diskCacheMisses++;

    DekoCompiler* compiler = new (std::nothrow) DekoCompiler(stage);
    if (!compiler) {
        fprintf(stderr, "[deko3d] failed to allocate shader compiler\n");
        return false;
    }

    bool compiled = compiler->CompileGlsl(glsl);
    if (!compiled) {
        fprintf(stderr, "[deko3d] failed to compile GLSL shader (stage=%d)\n", (int)stage);
        delete compiler;
        return false;
    }

    void* dkshData = nullptr;
    size_t dkshSize = 0;
    if (!compiler->OutputDkshToMemory(&dkshData, &dkshSize)) {
        fprintf(stderr, "[deko3d] failed to serialize shader to DKSH\n");
        delete compiler;
        return false;
    }
    delete compiler;

    storeCachedDksh(srcHash, stage, dkshData, dkshSize);

    const bool valid = deko3dInstallDksh(codeMemBlock, codeMemOffset, outShader, dkshData, dkshSize);
    free(dkshData);
    return valid;
}

static bool deko3dTryCreateFromSrcKey(u64 hash,
                                      const Deko3dShaderSrcKeyRec& rec,
                                      DkMemBlock codeMemBlock,
                                      uint32_t* codeMemOffset) {
    DkShader vs = {};
    DkShader fs = {};
    if (!deko3dLoadShaderFromCache(codeMemBlock, codeMemOffset, &vs,
                                   pipeline_stage_vertex, rec.vsSrcHash)) {
        return false;
    }
    if (!deko3dLoadShaderFromCache(codeMemBlock, codeMemOffset, &fs,
                                   pipeline_stage_fragment, rec.fsSrcHash)) {
        return false;
    }

    GPUCachedShaderEntry entry = {vs, fs, rec.numSamplers};
    s_shaderCache[hash] = entry;
    s_compileJob.outVS = vs;
    s_compileJob.outFS = fs;
    s_compileJob.outNumSamplers = entry.numSamplers;
    return true;
}

static bool deko3dShaderGetOrCreateOnWorker(u64 hash, const rainfall::shader::Config& config) {
    DkMemBlock codeMemBlock = deko3dGetCodeMemBlock();
    uint32_t* codeMemOffset = deko3dGetCodeMemOffsetPtr();
    if (!codeMemBlock || !codeMemOffset) {
        return false;
    }

    loadDiskCache();
    const u64 mapKey = srcMapKey(hash);
    Deko3dShaderSrcKeyRec keyRec = {};
    bool hasKey = false;
    ensureDiskCacheMutex();
    mutexLock(&s_diskCacheMutex);
    auto sk = s_srcKeys.find(mapKey);
    if (sk != s_srcKeys.end()) {
        keyRec = sk->second;
        hasKey = true;
    }
    mutexUnlock(&s_diskCacheMutex);
    if (hasKey) {
        if (deko3dTryCreateFromSrcKey(hash, keyRec, codeMemBlock, codeMemOffset)) {
            return true;
        }
    }

    int numSamplersInt = 0;
    std::string vsSource = rainfall::shadergen::vertexGLSL(config, kDekoShaderGenOptions);
    std::string fsSource = rainfall::shadergen::fragmentGLSL(config, kDekoShaderGenOptions, &numSamplersInt);

    if (!s_customVSSource.empty()) {
        size_t pos = vsSource.find("// INJECT_BEFORE_TRANSFORM");
        if (pos != std::string::npos) {
            std::string injection =
                "\n#define float3 vec3\n#define float4 vec4\n#define float2 vec2\n#define float1 float\n"
                "#define saturate(x) clamp(x, 0.0, 1.0)\n#define lerp(a,b,c) mix(a,b,c)\n" +
                s_customVSSource + "\n";
            vsSource.insert(pos + strlen("// INJECT_BEFORE_TRANSFORM"), injection);
        }
    }
    rainfall::shader::injectCustomFragment(fsSource, s_customFSSource, rainfall::shader::Lang::Glsl);

    const u64 vsSrcHash = rainfall::shadergen::fnv1aHashBytes(vsSource.c_str(), vsSource.size());
    const u64 fsSrcHash = rainfall::shadergen::fnv1aHashBytes(fsSource.c_str(), fsSource.size());

    DkShader vs = {};
    DkShader fs = {};
    if (!deko3dCompileShaderToDkImpl(codeMemBlock, codeMemOffset, &vs,
                                     pipeline_stage_vertex, vsSource.c_str())) {
        static int s_failLog = 0;
        if (s_failLog++ < 10) {
            fprintf(stderr, "[deko3d shader] VS FAILED hash=%llx\n", (unsigned long long)hash);
#if RF_DEKO3D_DEBUG
            fprintf(stderr, "%s\n", vsSource.c_str());
#endif
        }
        return false;
    }
    if (!deko3dCompileShaderToDkImpl(codeMemBlock, codeMemOffset, &fs,
                                     pipeline_stage_fragment, fsSource.c_str())) {
        static int s_failLog = 0;
        if (s_failLog++ < 10) {
            fprintf(stderr, "[deko3d shader] FS FAILED hash=%llx\n", (unsigned long long)hash);
#if RF_DEKO3D_DEBUG
            fprintf(stderr, "%s\n", fsSource.c_str());
#endif
        }
        return false;
    }

    Deko3dShaderSrcKeyRec rec = {};
    rec.mapKey = mapKey;
    rec.vsSrcHash = vsSrcHash;
    rec.fsSrcHash = fsSrcHash;
    rec.numSamplers = static_cast<u32>(numSamplersInt);
    storeSrcKey(rec);

    GPUCachedShaderEntry entry = {vs, fs, static_cast<u32>(numSamplersInt)};
    s_shaderCache[hash] = entry;
    s_compileJob.outVS = vs;
    s_compileJob.outFS = fs;
    s_compileJob.outNumSamplers = entry.numSamplers;
    return true;
}

static void deko3dCompileThreadEntry(void* /*arg*/) {
    while (true) {
        mutexLock(&s_compileJobMutex);
        while (!s_compileJobPending) {
            condvarWait(&s_compileJobCond, &s_compileJobMutex);
        }

        if (s_compileJob.type == Deko3dCompileJobType::ShaderGetOrCreate) {
            s_compileJob.success = false;
            if (s_compileJob.hasShaderConfig) {
                s_compileJob.success =
                    deko3dShaderGetOrCreateOnWorker(s_compileJob.shaderHash, s_compileJob.shaderConfig);
            }
        } else {
            s_compileJob.success = deko3dCompileShaderToDkImpl(
                s_compileJob.codeMemBlock,
                s_compileJob.codeMemOffset,
                s_compileJob.outShader,
                s_compileJob.stage,
                s_compileJob.glsl);
        }

        s_compileJobPending = false;
        s_compileJobDone = true;
        if (s_compileJob.type == Deko3dCompileJobType::ShaderGetOrCreate) {
            s_asyncShaderCompileInFlight = false;
            s_asyncShaderCompileHash = 0;
        }
        condvarWakeAll(&s_compileJobCond);
        mutexUnlock(&s_compileJobMutex);
    }
}

static void deko3dEnsureCompileThread() {
    if (s_compileThreadReady || s_compileThreadInitAttempted) {
        return;
    }
    s_compileThreadInitAttempted = true;

    mutexInit(&s_compileJobMutex);
    condvarInit(&s_compileJobCond);

    /* Let libnx allocate a page-aligned stack; user-provided BSS is often misaligned. */
    Result rc = threadCreate(&s_compileThread,
                             deko3dCompileThreadEntry,
                             nullptr,
                             nullptr,
                             kCompileThreadStackSize,
                             0x2B,
                             -2);
    if (R_FAILED(rc)) {
        fprintf(stderr, "[deko3d] failed to create shader compile thread: 0x%x\n", rc);
        return;
    }

    rc = threadStart(&s_compileThread);
    if (R_FAILED(rc)) {
        fprintf(stderr, "[deko3d] failed to start shader compile thread: 0x%x\n", rc);
        threadClose(&s_compileThread);
        return;
    }

    s_compileThreadReady = true;
}

static bool deko3dShaderGetOrCreateInternal(u64 hash,
                                            const rainfall::shader::Config* config,
                                            DkShader* outVS,
                                            DkShader* outFS,
                                            u32* outNumSamplers) {
    if (!deko3dContextIsReady()) {
        return false;
    }

    deko3dEnsureCompileThread();
    if (!s_compileThreadReady) {
        fprintf(stderr, "[deko3d] shader compile unavailable (worker thread not running)\n");
        return false;
    }

    mutexLock(&s_compileJobMutex);

    auto fillFromCache = [&]() -> bool {
        auto it = s_shaderCache.find(hash);
        if (it == s_shaderCache.end()) {
            return false;
        }
        if (outVS) {
            *outVS = it->second.vs;
        }
        if (outFS) {
            *outFS = it->second.fs;
        }
        if (outNumSamplers) {
            *outNumSamplers = it->second.numSamplers;
        }
        return true;
    };

    if (fillFromCache()) {
        mutexUnlock(&s_compileJobMutex);
        return true;
    }

    if (!config) {
        mutexUnlock(&s_compileJobMutex);
        return false;
    }

    /* Wait out any in-flight job (ours or another hash) so we can either take
     * the completed result or queue our own. Blocking here is intentional:
     * returning "not ready" skips the draw and leaves a black frame. */
    while (s_compileJobPending ||
           (s_asyncShaderCompileInFlight && s_asyncShaderCompileHash == hash)) {
        condvarWait(&s_compileJobCond, &s_compileJobMutex);
    }

    if (fillFromCache()) {
        mutexUnlock(&s_compileJobMutex);
        return true;
    }

    s_compileJob = {};
    s_compileJob.type = Deko3dCompileJobType::ShaderGetOrCreate;
    s_compileJob.shaderHash = hash;
    s_compileJob.shaderConfig = *config;
    s_compileJob.hasShaderConfig = true;
    s_compileJob.success = false;
    s_compileJobDone = false;
    s_compileJobPending = true;
    s_asyncShaderCompileInFlight = true;
    s_asyncShaderCompileHash = hash;
    condvarWakeOne(&s_compileJobCond);

    while (s_asyncShaderCompileInFlight && s_asyncShaderCompileHash == hash) {
        condvarWait(&s_compileJobCond, &s_compileJobMutex);
    }

    const bool ok = fillFromCache();
    mutexUnlock(&s_compileJobMutex);
    return ok;
}

} // namespace

void deko3dShaderSetCacheDir(const char* dir) {
    stopDiskCacheFlushThread();
    ensureDiskCacheMutex();
    clearDiskCacheMemory();
    s_shaderCacheDir[0] = 0;
    s_diskCacheHits = 0;
    s_diskCacheMisses = 0;

    if (!dir || !dir[0]) {
        return;
    }

    snprintf(s_shaderCacheDir, sizeof(s_shaderCacheDir), "%s", dir);
    ensureCacheDirExists();
    fprintf(stderr, "[deko3d shader] disk cache: %s/deko3d_shader_cache_v%u.bin\n",
            s_shaderCacheDir, (u32)rainfall::gpu::kCacheVersion);
    fflush(stderr);
    loadDiskCache();
    startDiskCacheFlushThread();
}

void deko3dShaderFlushDiskCache() {
    flushDiskCacheSync(false);
}

bool deko3dCompileShaderToDk(DkMemBlock codeMemBlock,
                             uint32_t* codeMemOffset,
                             DkShader* outShader,
                             pipeline_stage stage,
                             const char* glsl) {
    if (!outShader || !codeMemOffset || !glsl) {
        return false;
    }

    deko3dEnsureCompileThread();
    if (!s_compileThreadReady) {
        fprintf(stderr, "[deko3d] shader compile unavailable (worker thread not running)\n");
        return false;
    }


    mutexLock(&s_compileJobMutex);
    while (s_compileJobPending) {
        condvarWait(&s_compileJobCond, &s_compileJobMutex);
    }

    s_compileJob = {};
    s_compileJob.type = Deko3dCompileJobType::CompileStage;
    s_compileJob.stage = stage;
    s_compileJob.glslOwned = glsl;
    s_compileJob.glsl = s_compileJob.glslOwned.c_str();
    s_compileJob.codeMemBlock = codeMemBlock;
    s_compileJob.codeMemOffset = codeMemOffset;
    s_compileJob.outShader = outShader;
    s_compileJob.success = false;
    s_compileJobDone = false;
    s_compileJobPending = true;
    condvarWakeOne(&s_compileJobCond);

    while (!s_compileJobDone) {
        condvarWait(&s_compileJobCond, &s_compileJobMutex);
    }

    const bool success = s_compileJob.success;
    mutexUnlock(&s_compileJobMutex);
    return success;
}

namespace rainfall::gpu {
void switchShaderCacheDeko3d(u64 newSourceHash) {
    s_multiShaderCaches[s_currentShaderSourceHash] = std::move(s_shaderCache);
    s_shaderCache.clear();

    auto it = s_multiShaderCaches.find(newSourceHash);
    if (it != s_multiShaderCaches.end()) {
        s_shaderCache = std::move(it->second);
        s_multiShaderCaches.erase(it);
    }
    s_currentShaderSourceHash = newSourceHash;
}
} // namespace rainfall::gpu


namespace rainfall::deko3d {
bool shaderGetOrCreate(u64 hash,
                                          const shader::Config* config,
                                          DkShader* outVS,
                                          DkShader* outFS,
                                          u32* outNumSamplers) {
    return deko3dShaderGetOrCreateInternal(hash, config, outVS, outFS, outNumSamplers);
}
} // namespace rainfall::deko3d


void deko3dShaderInit(DkDevice device, DkMemBlock* outCodeMemBlock, uint32_t* outCodeMemOffset) {
    (void)device;
    deko3dEnsureCompileThread();
    if (outCodeMemBlock) {
        *outCodeMemBlock = deko3dGetCodeMemBlock();
    }
    if (outCodeMemOffset && deko3dGetCodeMemOffsetPtr()) {
        *outCodeMemOffset = *deko3dGetCodeMemOffsetPtr();
    }
}

void rainfall::backend::Deko3d::shaderInit() {
    deko3dShaderInit(deko3dGetDevice(), nullptr, nullptr);
}

void rainfall::backend::Deko3d::shaderShutdown() {
    s_shaderCache.clear();
    s_multiShaderCaches.clear();
    s_currentShaderSourceHash = 0;
    s_asyncShaderCompileInFlight = false;
    s_asyncShaderCompileHash = 0;
}

void rainfall::backend::Deko3d::shaderPrecompile() {
}

bool rainfall::backend::Deko3d::shaderGetOrCreate(u64 hash,
                                        const rainfall::shader::Config* config,
                                        rainfall::gpu::Handle* outVS,
                                        rainfall::gpu::Handle* outFS,
                                        u32* outNumSamplers) {
    DkShader vs = {};
    DkShader fs = {};
    bool ok = deko3dShaderGetOrCreateInternal(hash, config, &vs, &fs, outNumSamplers);
    if (outVS) {
        *outVS = ok ? static_cast<rainfall::gpu::Handle>(hash ^ 0xA5A5A5A5A5A5A5A5ULL) : rainfall::gpu::kHandleNull;
    }
    if (outFS) {
        *outFS = ok ? static_cast<rainfall::gpu::Handle>(hash) : rainfall::gpu::kHandleNull;
    }
    (void)vs;
    (void)fs;
    return ok;
}

void rainfall::backend::Deko3d::setCustomHLSLSource(const char* source) {
    setCustomHLSLSources(nullptr, source);
}

void rainfall::backend::Deko3d::precompileCustomHLSL(const char* source) {
    (void)source;
}

void rainfall::backend::Deko3d::setCustomHLSLSources(const char* vsSource, const char* fsSource) {
    std::string newVSSource = vsSource ? vsSource : "";
    std::string newFSSource = fsSource ? fsSource : "";
    if (newVSSource == s_customVSSource && newFSSource == s_customFSSource) {
        return;
    }

    std::string combined = newVSSource + "\n---VS-FS-SEPARATOR---\n" + newFSSource;
    u64 newHash = rainfall::shadergen::fnv1aHashBytes(combined.c_str(), combined.length());

    rainfall::gpu::switchShaderCacheDeko3d(newHash);
    rainfall::gpu::switchPipelineCacheDeko3d(newHash);

    s_customVSSource = newVSSource;
    s_customFSSource = newFSSource;
}

void rainfall::backend::Deko3d::precompileCustomHLSLSources(const char* vsSource, const char* fsSource) {
    (void)vsSource;
    (void)fsSource;
}

bool deko3dLoadTriangleShaders(DkDevice device,
                               DkMemBlock codeMemBlock,
                               uint32_t codeMemOffset,
                               DkShader* vertexShader,
                               DkShader* fragmentShader) {
    static const char* const kTriangleVertexShader = R"(
#version 460

const vec4 positions[3] = vec4[](
    vec4( 0.0, +1.0, 0.0, 1.0),
    vec4(-1.0, -1.0, 0.0, 1.0),
    vec4(+1.0, -1.0, 0.0, 1.0)
);

const vec4 colors[3] = vec4[](
    vec4(1.0, 0.0, 0.0, 1.0),
    vec4(0.0, 1.0, 0.0, 1.0),
    vec4(0.0, 0.0, 1.0, 1.0)
);

layout (location = 0) out vec4 outColor;

void main()
{
    gl_Position = positions[gl_VertexID];
    outColor = colors[gl_VertexID];
}
)";

    static const char* const kTriangleFragmentShader = R"(
#version 460

layout (location = 0) in vec4 inColor;
layout (location = 0) out vec4 outColor;

void main()
{
    outColor = inColor;
}
)";

    uint32_t offset = codeMemOffset;
    if (!deko3dCompileShaderToDk(codeMemBlock, &offset, vertexShader,
                                 pipeline_stage_vertex, kTriangleVertexShader)) {
        (void)device;
        return false;
    }
    if (!deko3dCompileShaderToDk(codeMemBlock, &offset, fragmentShader,
                                 pipeline_stage_fragment, kTriangleFragmentShader)) {
        return false;
    }
    if (deko3dGetCodeMemOffsetPtr()) {
        *deko3dGetCodeMemOffsetPtr() = offset;
    }
    return true;
}

uint32_t deko3dShaderCodeMemOffset() {
    return deko3dGetCodeMemOffsetPtr() ? *deko3dGetCodeMemOffsetPtr() : 0;
}
