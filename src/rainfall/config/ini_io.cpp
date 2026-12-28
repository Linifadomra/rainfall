#include "rainfall/config/ini.h"

#if RAINFALL_USE_INICPP

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "rainfall/utility/pc_windows.h"
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace rainfall::config {
namespace {

std::atomic<unsigned long long> g_tempSeq{0};

#ifdef _WIN32
bool utf8ToWide(const char* text, std::wstring& out) {
    out.clear();
    if (!text || text[0] == '\0') {
        return false;
    }
    const std::size_t len = std::strlen(text);
    if (len > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    const int wideLen = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, text, static_cast<int>(len), nullptr, 0);
    if (wideLen <= 0) {
        return false;
    }
    out.resize(static_cast<std::size_t>(wideLen));
    const int written = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, text, static_cast<int>(len), out.data(), wideLen);
    if (written != wideLen) {
        out.clear();
        return false;
    }
    return true;
}

bool writeAllWin32(HANDLE handle, const char* data, std::size_t size) {
    std::size_t writtenTotal = 0;
    while (writtenTotal < size) {
        const std::size_t remaining = size - writtenTotal;
        const DWORD chunk = remaining > 0x7fffffffu
                                ? static_cast<DWORD>(0x7fffffffu)
                                : static_cast<DWORD>(remaining);
        DWORD written = 0;
        if (WriteFile(handle, data + writtenTotal, chunk, &written, nullptr) == 0 || written == 0) {
            return false;
        }
        writtenTotal += written;
    }
    return true;
}
#else
bool writeAllPosix(int fd, const char* data, std::size_t size) {
    std::size_t writtenTotal = 0;
    while (writtenTotal < size) {
        const std::size_t remaining = size - writtenTotal;
        const std::size_t chunk = remaining > 0x7fffffffu ? 0x7fffffffu : remaining;
        const ssize_t n = write(fd, data + writtenTotal, chunk);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        writtenTotal += static_cast<std::size_t>(n);
    }
    return true;
}

#if !defined(__SWITCH__)
bool fsyncRetry(int fd) {
    while (fsync(fd) != 0) {
        if (errno == EINTR) {
            continue;
        }
        return false;
    }
    return true;
}

void syncParentDirectory(const char* path) {
    const std::string pathStr(path);
    const std::size_t slash = pathStr.find_last_of('/');
    const std::string dir =
        (slash == std::string::npos) ? "." : (slash == 0 ? "/" : pathStr.substr(0, slash));
    int flags = O_RDONLY;
#ifdef O_CLOEXEC
    flags |= O_CLOEXEC;
#endif
#ifdef O_DIRECTORY
    flags |= O_DIRECTORY;
#endif
    int dirFd = -1;
    do {
        dirFd = open(dir.c_str(), flags);
    } while (dirFd < 0 && errno == EINTR);
    if (dirFd >= 0) {
        (void)fsyncRetry(dirFd);
        close(dirFd);
    }
}
#endif
#endif

} // namespace

void* openReadUtf8(const char* filename) {
    if (!filename || filename[0] == '\0') {
        return nullptr;
    }
#ifdef _WIN32
    std::wstring wpath;
    if (!utf8ToWide(filename, wpath)) {
        return nullptr;
    }
    HANDLE hFile = CreateFileW(
        wpath.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return nullptr;
    }
    const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(hFile), _O_RDONLY | _O_BINARY);
    if (fd < 0) {
        CloseHandle(hFile);
        return nullptr;
    }
    std::FILE* fp = _fdopen(fd, "rb");
    if (!fp) {
        _close(fd);
        return nullptr;
    }
    return fp;
#else
    return std::fopen(filename, "rb");
#endif
}

char* readLineUtf8(char* str, int num, void* stream) {
    if (!stream || !str || num <= 0) {
        return nullptr;
    }
    return std::fgets(str, num, static_cast<std::FILE*>(stream));
}

void closeReadUtf8(void* stream) {
    if (stream) {
        std::fclose(static_cast<std::FILE*>(stream));
    }
}

bool writeFileAtomicUtf8(const char* filename, const char* data, std::size_t size) {
    if (!filename || filename[0] == '\0' || (size > 0 && !data)) {
        return false;
    }

#ifdef _WIN32
    std::wstring wDest;
    if (!utf8ToWide(filename, wDest)) {
        return false;
    }

    const DWORD pid = GetCurrentProcessId();
    std::wstring wTmp;
    HANDLE hFile = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 64; ++attempt) {
        const unsigned long long seq = g_tempSeq.fetch_add(1, std::memory_order_relaxed);
        wTmp = wDest + L".tmp." + std::to_wstring(pid) + L"." + std::to_wstring(seq);
        hFile = CreateFileW(wTmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile != INVALID_HANDLE_VALUE) {
            break;
        }
        if (GetLastError() != ERROR_FILE_EXISTS) {
            return false;
        }
    }
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    const bool wrote = writeAllWin32(hFile, data, size);
    const bool flushed = wrote && (FlushFileBuffers(hFile) != 0);
    const bool closed = (CloseHandle(hFile) != 0);
    if (!flushed || !closed) {
        DeleteFileW(wTmp.c_str());
        return false;
    }

    // Never delete destination before replacing; MoveFileExW swaps atomically.
    static constexpr DWORD kRetryDelaysMs[] = {1, 2, 5, 10, 20};
    for (int attempt = 0; attempt <= 5; ++attempt) {
        if (MoveFileExW(wTmp.c_str(), wDest.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) {
            return true;
        }
        const DWORD err = GetLastError();
        if (err != ERROR_SHARING_VIOLATION && err != ERROR_ACCESS_DENIED) {
            break;
        }
        if (attempt < 5) {
            Sleep(kRetryDelaysMs[attempt]);
        }
    }

    DeleteFileW(wTmp.c_str());
    return false;
#else
    const unsigned long pid = static_cast<unsigned long>(getpid());
    int openFlags = O_WRONLY | O_CREAT | O_EXCL;
#ifdef O_CLOEXEC
    openFlags |= O_CLOEXEC;
#endif
    std::string tmpPath;
    int fd = -1;
    for (int attempt = 0; attempt < 64; ++attempt) {
        const unsigned long long seq = g_tempSeq.fetch_add(1, std::memory_order_relaxed);
        tmpPath = std::string(filename) + ".tmp." + std::to_string(pid) + "." + std::to_string(seq);
        do {
            fd = open(tmpPath.c_str(), openFlags, 0666);
        } while (fd < 0 && errno == EINTR);
        if (fd >= 0) {
            break;
        }
        if (errno != EEXIST) {
            return false;
        }
    }
    if (fd < 0) {
        return false;
    }

    const bool wrote = writeAllPosix(fd, data, size);
#if !defined(__SWITCH__)
    const bool synced = wrote && fsyncRetry(fd);
#else
    const bool synced = wrote;
#endif
    const bool closed = (close(fd) == 0);
    if (!synced || !closed) {
        unlink(tmpPath.c_str());
        return false;
    }

    if (std::rename(tmpPath.c_str(), filename) != 0) {
#if defined(__SWITCH__)
        if (errno == EEXIST) {
            std::remove(filename);
            if (std::rename(tmpPath.c_str(), filename) == 0) {
                return true;
            }
        }
#endif
        unlink(tmpPath.c_str());
        return false;
    }

#if !defined(__SWITCH__)
    syncParentDirectory(filename);
#endif
    return true;
#endif
}

} // namespace rainfall::config

#endif // RAINFALL_USE_INICPP
