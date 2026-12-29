#include "rainfall/render/gpu/cache_io.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <string>
#include <windows.h>
#else
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace rainfall::cache {
namespace {

struct CacheCrcTable {
    u32 v[256];
    CacheCrcTable() {
        for (u32 i = 0; i < 256; i++) {
            u32 c = i;
            for (int k = 0; k < 8; k++)
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            v[i] = c;
        }
    }
};

const CacheCrcTable& crcTable() {
    static CacheCrcTable table;
    return table;
}

struct CacheLogHeader {
    u32 magic;
    u32 formatVersion;
    u32 recordSize;
    u32 headerCrc;
};

struct CacheBlobHeader {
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

#ifdef _WIN32
std::wstring utf8ToWide(const char* text) {
    if (!text || !text[0])
        return {};
    const int srcLen = (int)strlen(text);
    UINT codePage = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    int length = MultiByteToWideChar(codePage, flags, text, srcLen, nullptr, 0);
    if (length <= 0) {
        codePage = CP_ACP;
        flags = 0;
        length = MultiByteToWideChar(codePage, flags, text, srcLen, nullptr, 0);
    }
    if (length <= 0)
        return {};
    std::wstring wide((size_t)length, L'\0');
    MultiByteToWideChar(codePage, flags, text, srcLen, wide.data(), length);
    return wide;
}
#endif

FILE* openCacheFile(const char* path, const char* mode) {
#ifdef _WIN32
    const std::wstring widePath = utf8ToWide(path);
    if (widePath.empty())
        return nullptr;
    const std::wstring wideMode(mode, mode + strlen(mode));
    return _wfopen(widePath.c_str(), wideMode.c_str());
#else
    return fopen(path, mode);
#endif
}

void removeCacheFile(const char* path) {
#ifdef _WIN32
    const std::wstring widePath = utf8ToWide(path);
    if (!widePath.empty())
        _wremove(widePath.c_str());
#else
    remove(path);
#endif
}

bool replaceFile(const char* tmpPath, const char* path) {
#ifdef _WIN32
    const std::wstring wideTmp = utf8ToWide(tmpPath);
    const std::wstring wideDst = utf8ToWide(path);
    if (!wideTmp.empty() && !wideDst.empty() &&
        MoveFileExW(wideTmp.c_str(), wideDst.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        return true;
    }
#else
    if (rename(tmpPath, path) == 0)
        return true;
#endif
    removeCacheFile(tmpPath);
    return false;
}

bool writeFileAtomic(const char* path, const void* data, size_t size) {
    char tmpPath[1024];
    if (!buildTempPath(tmpPath, sizeof(tmpPath), path))
        return false;

    FILE* f = openCacheFile(tmpPath, "wb");
    if (!f)
        return false;

    bool ok = (size == 0) || (fwrite(data, 1, size, f) == size);
    if (fclose(f) != 0)
        ok = false;

    if (!ok) {
        removeCacheFile(tmpPath);
        return false;
    }
    return replaceFile(tmpPath, path);
}

u8* readWholeFile(const char* path, size_t* outSize) {
    FILE* f = openCacheFile(path, "rb");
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
    FILE* f = openCacheFile(path, "rb");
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
        removeCacheFile(path);
        return;
    }
    if (validBytes > size)
        validBytes = size;
    if (!writeFileAtomic(path, buf, validBytes))
        removeCacheFile(path);
    free(buf);
}

struct CacheLogScan {
    u8*    buf;
    size_t bodyStart;
    size_t bodyEnd;
    u32    count;
};

bool logScanReadOnly(const char* path, u32 magic, u32 recordSize, CacheLogScan* out) {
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

    const size_t headerSize = sizeof(CacheLogHeader);
    if (size < headerSize) {
        free(buf);
        return false;
    }

    CacheLogHeader header;
    memcpy(&header, buf, headerSize);
    if (header.magic != magic || header.formatVersion != (u32)rainfall::gpu::kLogFormatVersion ||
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
} // namespace rainfall::cache


namespace rainfall::cache {
u32 crc32(const void* data, size_t len) {
    const CacheCrcTable& table = crcTable();
    const u8* p = (const u8*)data;
    u32 c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++)
        c = table.v[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

u32 logLoad(const char* path, u32 magic, u32 recordSize,
                              CacheLogRecordFn onRecord, void* user) {
    if (!path || !path[0] || recordSize == 0)
        return 0;

    size_t size = 0;
    u8* buf = readWholeFile(path, &size);
    if (!buf)
        return 0;

    const size_t headerSize = sizeof(CacheLogHeader);
    if (size < headerSize) {
        free(buf);
        removeCacheFile(path);
        return 0;
    }

    CacheLogHeader header;
    memcpy(&header, buf, headerSize);
    if (header.magic != magic || header.formatVersion != (u32)gpu::kLogFormatVersion ||
        header.recordSize != recordSize ||
        header.headerCrc != rainfall::cache::crc32(buf, headerSize - sizeof(u32))) {
        free(buf);
        removeCacheFile(path);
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
        removeCacheFile(path);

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

    const size_t headerSize = sizeof(CacheLogHeader);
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
        removeCacheFile(path);
    }

    size_t total = (needHeader ? headerSize : 0) + frameSize * count;
    u8 stackBuf[512];
    u8* frame = (total <= sizeof(stackBuf)) ? stackBuf : (u8*)malloc(total);
    if (!frame)
        return false;

    size_t offset = 0;
    if (needHeader) {
        CacheLogHeader header;
        header.magic = magic;
        header.formatVersion = (u32)gpu::kLogFormatVersion;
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

    FILE* f = openCacheFile(path, "ab");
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

    CacheLogScan src;
    if (!logScanReadOnly(srcPath, magic, recordSize, &src))
        return 0;
    if (src.count == 0) {
        free(src.buf);
        return 0;
    }

    rainfall::cache::logLoad(dstPath, magic, recordSize, nullptr, nullptr);

    CacheLogScan dst;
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

    const size_t headerSize = sizeof(CacheBlobHeader);
    u8* buf = (u8*)malloc(headerSize + size);
    if (!buf)
        return false;

    CacheBlobHeader header;
    header.magic = kCacheBlobMagic;
    header.formatVersion = (u32)gpu::kBlobFormatVersion;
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

    const size_t headerSize = sizeof(CacheBlobHeader);
    if (size < headerSize) {
        free(buf);
        removeCacheFile(path);
        return false;
    }

    CacheBlobHeader header;
    memcpy(&header, buf, headerSize);
    if (header.magic != kCacheBlobMagic ||
        header.formatVersion != (u32)gpu::kBlobFormatVersion ||
        (size_t)header.payloadSize != size - headerSize || header.payloadSize == 0 ||
        header.payloadCrc != rainfall::cache::crc32(buf + headerSize, (size_t)header.payloadSize)) {
        free(buf);
        removeCacheFile(path);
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

void blobRemove(const char* path) {
    if (!path || !path[0])
        return;
    removeCacheFile(path);
}

bool ensureDir(const char* path) {
    if (!path || !path[0])
        return false;
#ifdef _WIN32
    std::wstring wide = utf8ToWide(path);
    if (wide.empty())
        return false;
    for (wchar_t& ch : wide) {
        if (ch == L'/') ch = L'\\';
    }
    while (wide.size() > 1 && wide.back() == L'\\') {
        if (wide.size() == 3 && wide[1] == L':')
            break;
        wide.pop_back();
    }
    size_t start = 0;
    if (wide.rfind(L"\\\\?\\UNC\\", 0) == 0) {
        size_t s = wide.find(L'\\', 8);
        if (s == std::wstring::npos) return false;
        size_t sh = wide.find(L'\\', s + 1);
        start = (sh == std::wstring::npos) ? wide.size() : sh + 1;
    } else if (wide.rfind(L"\\\\?\\", 0) == 0 && wide.size() >= 6 && wide[5] == L':') {
        start = (wide.size() > 6 && wide[6] == L'\\') ? 7 : 6;
    } else if (wide.rfind(L"\\\\", 0) == 0) {
        size_t s = wide.find(L'\\', 2);
        if (s == std::wstring::npos) return false;
        size_t sh = wide.find(L'\\', s + 1);
        start = (sh == std::wstring::npos) ? wide.size() : sh + 1;
    } else if (wide.size() >= 2 && wide[1] == L':') {
        start = (wide.size() > 2 && wide[2] == L'\\') ? 3 : 2;
    }
    for (size_t i = start; i <= wide.size(); i++) {
        if (i == wide.size() || wide[i] == L'\\') {
            if (i > start) {
                std::wstring sub = wide.substr(0, i);
                DWORD attrs = GetFileAttributesW(sub.c_str());
                if (attrs != INVALID_FILE_ATTRIBUTES) {
                    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
                        return false;
                    continue;
                }
                if (!CreateDirectoryW(sub.c_str(), nullptr)) {
                    DWORD err = GetLastError();
                    if (err != ERROR_ALREADY_EXISTS)
                        return false;
                    attrs = GetFileAttributesW(sub.c_str());
                    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
                        return false;
                }
            }
        }
    }
    DWORD finalAttrs = GetFileAttributesW(wide.c_str());
    return finalAttrs != INVALID_FILE_ATTRIBUTES && (finalAttrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    char tmp[1024];
    int n = snprintf(tmp, sizeof(tmp), "%s", path);
    if (n <= 0 || (size_t)n >= sizeof(tmp))
        return false;
    size_t start = 1;
    const char* colon = strchr(tmp, ':');
    if (colon && colon[1] == '/')
        start = (size_t)(colon - tmp) + 2;
    for (size_t i = start; i <= (size_t)n; i++) {
        if (tmp[i] == '/' || tmp[i] == '\0') {
            char saved = tmp[i];
            tmp[i] = '\0';
            if (tmp[0] != '\0') {
                struct stat st = {};
                if (stat(tmp, &st) == 0) {
                    if (!S_ISDIR(st.st_mode))
                        return false;
                } else if (mkdir(tmp, 0777) != 0) {
                    if (errno != EEXIST || stat(tmp, &st) != 0 || !S_ISDIR(st.st_mode))
                        return false;
                }
            }
            tmp[i] = saved;
        }
    }
    struct stat finalSt = {};
    return stat(tmp, &finalSt) == 0 && S_ISDIR(finalSt.st_mode);
#endif
}
} // namespace rainfall::cache

