#include "tex_disk_cache_c3d.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#ifdef __3DS__
#define RF_TEXDISK_DEFAULT_DIR "sdmc:/3ds/couragereborn/texcache"
#else
#define RF_TEXDISK_DEFAULT_DIR "./texcache"
#endif

static int  s_enabled = 1;
static char s_dir[256] = RF_TEXDISK_DEFAULT_DIR;
static int  s_dirReady = 0;

extern "C" void rfTexDiskCacheSetEnabled(int enabled) {
    s_enabled = enabled ? 1 : 0;
}

extern "C" void rfTexDiskCacheSetDir(const char* dir) {
    if (!dir) return;
    strncpy(s_dir, dir, sizeof(s_dir) - 1);
    s_dir[sizeof(s_dir) - 1] = 0;
    s_dirReady = 0;
}

static void ensureDir(void) {
    if (s_dirReady) return;
    char path[256];
    strncpy(path, s_dir, sizeof(path) - 1);
    path[sizeof(path) - 1] = 0;
    for (char* p = path + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(path, 0777);
            *p = '/';
        }
    }
    mkdir(path, 0777);
    s_dirReady = 1;
}

static void buildPath(char* out, u32 outSize, u32 hash) {
    snprintf(out, outSize, "%s/%08x.rftex", s_dir, hash);
}

extern "C" int rfTexDiskCacheLoad(u32 hash, u8 picaFormat, u16 potW, u16 potH,
                                  u8* dst, u32 dstBytes) {
    if (!s_enabled || !dst) return 0;

    char path[288];
    buildPath(path, sizeof(path), hash);

    FILE* f = fopen(path, "rb");
    if (!f) return 0;

    RFTexDiskHeader h;
    if (fread(&h, sizeof(h), 1, f) != 1) { fclose(f); return 0; }

    if (h.magic != RF_TEXDISK_MAGIC || h.version != RF_TEXDISK_VERSION ||
        h.hash != hash || h.picaFormat != picaFormat ||
        h.potW != potW || h.potH != potH ||
        h.dataBytes != dstBytes) {
        fclose(f);
        return 0;
    }

    size_t got = fread(dst, 1, h.dataBytes, f);
    fclose(f);
    return got == h.dataBytes ? 1 : 0;
}

extern "C" void rfTexDiskCacheStore(u32 hash, u8 picaFormat, u16 srcW, u16 srcH,
                                    u16 potW, u16 potH, const u8* data, u32 dataBytes) {
    if (!s_enabled || !data || dataBytes == 0) return;

    ensureDir();

    char path[288];
    buildPath(path, sizeof(path), hash);

    FILE* f = fopen(path, "wb");
    if (!f) return;

    RFTexDiskHeader h;
    h.magic = RF_TEXDISK_MAGIC;
    h.version = RF_TEXDISK_VERSION;
    h.hash = hash;
    h.picaFormat = picaFormat;
    h.reserved0 = 0;
    h.srcW = srcW;
    h.srcH = srcH;
    h.potW = potW;
    h.potH = potH;
    h.dataBytes = dataBytes;

    if (fwrite(&h, sizeof(h), 1, f) == 1) {
        fwrite(data, 1, dataBytes, f);
    }
    fclose(f);
}
