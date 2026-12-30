#pragma once

#include "dolphin/types.h"
#include "rainfall/dvd_hook.hpp"

#include <cstdio>

namespace rainfall::audio {

class AstFile {
public:
    bool open(const char* path) {
        close();
        const DvdFileHook* hook = getDvdFileHook();
        if (hook && hook->exists(path)) {
            u32 length = 0;
            if (!hook->openFile(path, &m_discHandle, &length)) return false;
            m_hook = hook;
            return true;
        }
        m_diskFile = std::fopen(path, "rb");
        return m_diskFile != nullptr;
    }

    void close() {
        if (m_hook) m_hook->closeFile(m_discHandle);
        if (m_diskFile) std::fclose(m_diskFile);
        *this = {};
    }

    bool seek(long offset) {
        if (m_hook) {
            m_discOffset = (s32)offset;
            return true;
        }
        return std::fseek(m_diskFile, offset, SEEK_SET) == 0;
    }

    bool read(void* buffer, u32 length) {
        if (m_hook) {
            const s32 bytesRead = m_hook->readFile(m_discHandle, buffer, (s32)length, m_discOffset);
            if (bytesRead > 0) m_discOffset += bytesRead;
            return bytesRead == (s32)length;
        }
        return std::fread(buffer, 1, length, m_diskFile) == length;
    }

    explicit operator bool() const { return m_hook || m_diskFile; }

private:
    const DvdFileHook* m_hook = nullptr;
    void* m_discHandle = nullptr;
    s32 m_discOffset = 0;
    std::FILE* m_diskFile = nullptr;
};

} // namespace rainfall::audio
