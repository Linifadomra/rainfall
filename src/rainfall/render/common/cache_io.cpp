#include "rainfall/render/gpu/cache_io.h"

#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace {

struct RFCacheCrcTable {
    u32 v[256];
    RFCacheCrcTable() {
        for (u32 i = 0; i < 256; i++) {
            u32 c = i;
            for (int k = 0; k < 8; k++)
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            v[i] = c;
        }
    }
};

const RFCacheCrcTable& crcTable() {
    static RFCacheCrcTable table;
    return table;
}

struct RFCacheLogHeader {
    u32 magic;
    u32 formatVersion;
    u32 recordSize;
    u32 headerCrc;
};

struct RFCacheBlobHeader {
    u32 magic;
    u32 formatVersion;
    u32 payloadSize;
    u32 payloadCrc;
};

const u32 kCacheBlobMagic = 0x43424652u;

std::atomic<unsigned> g_tempPathCounter(0);

unsigned currentProcessId() {
#ifdef _WIN32
    return (unsigned)GetCurrentProcessId();
#else
    return (unsigned)getpid();
#endif
}

bool buildTempPath(char* out, size_t outSize, const char* path) {
    unsigned pid = currentProcessId();
    unsigned seq = g_tempPathCounter.fetch_add(1, std::memory_order_relaxed);
    int written = snprintf(out, outSize, "%s.tmp.%08x.%08x", path, pid, seq);
    if (written < 0 || (size_t)written >= outSize)
        return false;
    return true;
}

bool replaceFile(const char* tmpPath, const char* path) {
#ifdef _WIN32
    if (MoveFileExA(tmpPath, path, MOVEFILE_REPLACE_EXISTING))
        return true;
#else
    if (rename(tmpPath, path) == 0)
        return true;
#endif
    remove(tmpPath);
    return false;
}

bool writeFileAtomic(const char* path, const void* data, size_t size) {
    char tmpPath[640];
    if (!buildTempPath(tmpPath, sizeof(tmpPath), path))
        return false;

    FILE* f = fopen(tmpPath, "wb");
    if (!f)
        return false;

    bool ok = (size == 0) || (fwrite(data, 1, size, f) == size);
    if (fclose(f) != 0)
        ok = false;

    if (!ok) {
        remove(tmpPath);
        return false;
    }
    return replaceFile(tmpPath, path);
}

u8* readWholeFile(const char* path, size_t* outSize) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return nullptr;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return nullptr;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return nullptr;
    }
    u8* buf = (u8*)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return nullptr;
    }
    size_t got = (sz > 0) ? fread(buf, 1, (size_t)sz, f) : 0;
    fclose(f);
    if (got != (size_t)sz) {
        free(buf);
        return nullptr;
    }
    *outSize = got;
    return buf;
}

long fileSize(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return -1;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    long sz = ftell(f);
    fclose(f);
    return sz;
}

void truncateFileTo(const char* path, size_t validBytes) {
    size_t size = 0;
    u8* buf = readWholeFile(path, &size);
    if (!buf) {
        remove(path);
        return;
    }
    if (validBytes > size)
        validBytes = size;
    if (!writeFileAtomic(path, buf, validBytes))
        remove(path);
    free(buf);
}

struct RFCacheLogScan {
    u8*    buf;
    size_t bodyStart;
    size_t bodyEnd;
    u32    count;
};

bool logScanReadOnly(const char* path, u32 magic, u32 recordSize, RFCacheLogScan* out) {
    out->buf = nullptr;
    out->bodyStart = 0;
    out->bodyEnd = 0;
    out->count = 0;

    if (!path || !path[0] || recordSize == 0)
        return false;

    size_t size = 0;
    u8* buf = readWholeFile(path, &size);
    if (!buf)
        return false;

    const size_t headerSize = sizeof(RFCacheLogHeader);
    if (size < headerSize) {
        free(buf);
        return false;
    }

    RFCacheLogHeader header;
    memcpy(&header, buf, headerSize);
    if (header.magic != magic || header.formatVersion != (u32)RF_CACHE_LOG_FORMAT_VERSION ||
        header.recordSize != recordSize ||
        header.headerCrc != rainfall::cache::crc32(buf, headerSize - sizeof(u32))) {
        free(buf);
        return false;
    }

    const size_t frameSize = sizeof(u32) + (size_t)recordSize;
    size_t validEnd = headerSize;
    u32 count = 0;
    while (validEnd + frameSize <= size) {
        u32 crc;
        memcpy(&crc, buf + validEnd, sizeof(crc));
        if (crc != rainfall::cache::crc32(buf + validEnd + sizeof(u32), recordSize))
            break;
        validEnd += frameSize;
        count++;
    }

    out->buf = buf;
    out->bodyStart = headerSize;
    out->bodyEnd = validEnd;
    out->count = count;
    return true;
}

u64 recordFingerprint(const u8* record, u32 recordSize) {
    u64 h = 0xcbf29ce484222325ULL;
    for (u32 i = 0; i < recordSize; i++) {
        h ^= (u64)record[i];
        h *= 0x100000001b3ULL;
    }
    return h;
}

int compareU64(const void* a, const void* b) {
    u64 lhs = *(const u64*)a;
    u64 rhs = *(const u64*)b;
    if (lhs < rhs) return -1;
    if (lhs > rhs) return 1;
    return 0;
}

size_t lowerBoundU64(const u64* values, size_t count, u64 key) {
    size_t lo = 0;
    size_t hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (values[mid] < key)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

}

namespace rainfall::cache {
u32 crc32(const void* data, size_t len) {
    const RFCacheCrcTable& table = crcTable();
    const u8* p = (const u8*)data;
    u32 c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++)
        c = table.v[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

u32 logLoad(const char* path, u32 magic, u32 recordSize,
                              RFCacheLogRecordFn onRecord, void* user) {
    if (!path || !path[0] || recordSize == 0)
        return 0;

    size_t size = 0;
    u8* buf = readWholeFile(path, &size);
    if (!buf)
        return 0;

    const size_t headerSize = sizeof(RFCacheLogHeader);
    if (size < headerSize) {
        free(buf);
        remove(path);
        return 0;
    }

    RFCacheLogHeader header;
    memcpy(&header, buf, headerSize);
    if (header.magic != magic || header.formatVersion != (u32)RF_CACHE_LOG_FORMAT_VERSION ||
        header.recordSize != recordSize ||
        header.headerCrc != rainfall::cache::crc32(buf, headerSize - sizeof(u32))) {
        free(buf);
        remove(path);
        return 0;
    }

    const size_t frameSize = sizeof(u32) + (size_t)recordSize;
    size_t validEnd = headerSize;
    u32 count = 0;

    while (validEnd + frameSize <= size) {
        u32 crc;
        memcpy(&crc, buf + validEnd, sizeof(crc));
        if (crc != rainfall::cache::crc32(buf + validEnd + sizeof(u32), recordSize))
            break;
        validEnd += frameSize;
        count++;
    }

    if (validEnd != size && !writeFileAtomic(path, buf, validEnd))
        remove(path);

    if (onRecord && count > 0) {
        void* aligned = malloc(recordSize);
        if (aligned) {
            for (size_t offset = headerSize; offset < validEnd; offset += frameSize) {
                memcpy(aligned, buf + offset + sizeof(u32), recordSize);
                onRecord(aligned, user);
            }
            free(aligned);
        }
    }

    free(buf);
    return count;
}

bool logAppendMany(const char* path, u32 magic, u32 recordSize,
                                     const void* records, size_t count) {
    if (!path || !path[0] || !records || recordSize == 0 || count == 0)
        return false;

    const size_t headerSize = sizeof(RFCacheLogHeader);
    const size_t frameSize = sizeof(u32) + (size_t)recordSize;

    bool needHeader = true;
    long existing = fileSize(path);
    if (existing >= (long)headerSize) {
        needHeader = false;
        size_t body = (size_t)existing - headerSize;
        size_t remainder = body % frameSize;
        if (remainder != 0)
            truncateFileTo(path, (size_t)existing - remainder);
    } else if (existing >= 0) {
        remove(path);
    }

    size_t total = (needHeader ? headerSize : 0) + frameSize * count;
    u8 stackBuf[512];
    u8* frame = (total <= sizeof(stackBuf)) ? stackBuf : (u8*)malloc(total);
    if (!frame)
        return false;

    size_t offset = 0;
    if (needHeader) {
        RFCacheLogHeader header;
        header.magic = magic;
        header.formatVersion = (u32)RF_CACHE_LOG_FORMAT_VERSION;
        header.recordSize = recordSize;
        header.headerCrc = rainfall::cache::crc32(&header, headerSize - sizeof(u32));
        memcpy(frame, &header, headerSize);
        offset += headerSize;
    }

    const u8* src = (const u8*)records;
    for (size_t i = 0; i < count; i++) {
        u32 crc = rainfall::cache::crc32(src, recordSize);
        memcpy(frame + offset, &crc, sizeof(crc));
        memcpy(frame + offset + sizeof(crc), src, recordSize);
        offset += frameSize;
        src += recordSize;
    }

    FILE* f = fopen(path, "ab");
    if (!f) {
        if (frame != stackBuf)
            free(frame);
        return false;
    }

    bool ok = (fwrite(frame, 1, total, f) == total);
    if (ok)
        ok = (fflush(f) == 0);
    if (fclose(f) != 0)
        ok = false;

    if (frame != stackBuf)
        free(frame);
    return ok;
}

bool logAppend(const char* path, u32 magic, u32 recordSize, const void* record) {
    return rainfall::cache::logAppendMany(path, magic, recordSize, record, 1);
}

u32 logMerge(const char* srcPath, const char* dstPath, u32 magic,
                               u32 recordSize) {
    if (!srcPath || !srcPath[0] || !dstPath || !dstPath[0] || recordSize == 0)
        return 0;

    RFCacheLogScan src;
    if (!logScanReadOnly(srcPath, magic, recordSize, &src))
        return 0;
    if (src.count == 0) {
        free(src.buf);
        return 0;
    }

    rainfall::cache::logLoad(dstPath, magic, recordSize, nullptr, nullptr);

    RFCacheLogScan dst;
    bool haveDst = logScanReadOnly(dstPath, magic, recordSize, &dst);
    if (!haveDst) {
        dst.buf = nullptr;
        dst.count = 0;
    }

    const size_t frameSize = sizeof(u32) + (size_t)recordSize;
    size_t knownCap = (size_t)dst.count + (size_t)src.count;
    u64* known = (u64*)malloc(knownCap * sizeof(u64));
    u8* staging = (u8*)malloc((size_t)src.count * recordSize);
    if (!known || !staging) {
        free(known);
        free(staging);
        free(src.buf);
        free(dst.buf);
        return 0;
    }

    size_t knownCount = 0;
    for (size_t offset = dst.bodyStart; offset < dst.bodyEnd; offset += frameSize) {
        known[knownCount++] = recordFingerprint(dst.buf + offset + sizeof(u32), recordSize);
    }
    if (knownCount > 1)
        qsort(known, knownCount, sizeof(u64), compareU64);

    size_t stagedCount = 0;
    for (size_t offset = src.bodyStart; offset < src.bodyEnd; offset += frameSize) {
        const u8* record = src.buf + offset + sizeof(u32);
        u64 fingerprint = recordFingerprint(record, recordSize);
        size_t pos = lowerBoundU64(known, knownCount, fingerprint);
        if (pos < knownCount && known[pos] == fingerprint)
            continue;
        memmove(known + pos + 1, known + pos, (knownCount - pos) * sizeof(u64));
        known[pos] = fingerprint;
        knownCount++;
        memcpy(staging + stagedCount * recordSize, record, recordSize);
        stagedCount++;
    }

    u32 appended = 0;
    if (stagedCount > 0 &&
        rainfall::cache::logAppendMany(dstPath, magic, recordSize, staging, stagedCount)) {
        appended = (u32)stagedCount;
    }

    free(known);
    free(staging);
    free(src.buf);
    free(dst.buf);
    return appended;
}

bool blobWrite(const char* path, const void* data, size_t size) {
    if (!path || !path[0] || (!data && size != 0))
        return false;
    if (size > 0xFFFFFFFFu)
        return false;

    const size_t headerSize = sizeof(RFCacheBlobHeader);
    u8* buf = (u8*)malloc(headerSize + size);
    if (!buf)
        return false;

    RFCacheBlobHeader header;
    header.magic = kCacheBlobMagic;
    header.formatVersion = (u32)RF_CACHE_BLOB_FORMAT_VERSION;
    header.payloadSize = (u32)size;
    header.payloadCrc = rainfall::cache::crc32(data, size);
    memcpy(buf, &header, headerSize);
    if (size > 0)
        memcpy(buf + headerSize, data, size);

    bool ok = writeFileAtomic(path, buf, headerSize + size);
    free(buf);
    return ok;
}

bool blobRead(const char* path, void** outData, size_t* outSize) {
    if (!path || !path[0] || !outData || !outSize)
        return false;

    size_t size = 0;
    u8* buf = readWholeFile(path, &size);
    if (!buf)
        return false;

    const size_t headerSize = sizeof(RFCacheBlobHeader);
    if (size < headerSize) {
        free(buf);
        remove(path);
        return false;
    }

    RFCacheBlobHeader header;
    memcpy(&header, buf, headerSize);
    if (header.magic != kCacheBlobMagic ||
        header.formatVersion != (u32)RF_CACHE_BLOB_FORMAT_VERSION ||
        (size_t)header.payloadSize != size - headerSize || header.payloadSize == 0 ||
        header.payloadCrc != rainfall::cache::crc32(buf + headerSize, (size_t)header.payloadSize)) {
        free(buf);
        remove(path);
        return false;
    }

    memmove(buf, buf + headerSize, (size_t)header.payloadSize);
    *outData = buf;
    *outSize = (size_t)header.payloadSize;
    return true;
}

void blobFree(void* data) {
    free(data);
}
} // namespace rainfall::cache

