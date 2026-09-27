/**
 * @file card.cpp
 * @brief Speaks to Dolphin SDK's CARD subsystem.
 */

#include "rainfall/mem/card.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <string>
#include <vector>

namespace rainfall::card {

static NullMemcardBackend s_nullBackend;
static MemcardBackend* s_backend = &s_nullBackend;
OpenFile s_openFiles[MAX_OPEN_FILES] = {};
size_t s_lastTransferLength[2] = {};

void SetBackend(MemcardBackend* backend)
{
    s_backend = backend ? backend : &s_nullBackend;
}

MemcardBackend& GetBackend()
{
    return *s_backend;
}

u32 MemcardBackend::CalcChecksum16(const u8* data, size_t size)
{
    u16 high = 0, low = 0;
    const u16* d = reinterpret_cast<const u16*>(data);
    for (size_t i = 0; i < size / 2; ++i) {
        high += d[i];
        low += static_cast<u16>(~d[i]);
    }
    return (static_cast<u32>(high) << 16) | low;
}

u64 MemcardBackend::CalcChecksumGameData(const u8* data, size_t size)
{
    u32 high = 0, low = 0;
    for (size_t i = 0; i < size; ++i) {
        high += data[i];
        low += ~static_cast<u32>(data[i]);
    }
    return (static_cast<u64>(high) << 32) | low;
}

Result MemcardBackend::mount(int channel)
{
    if (channel < 0)
        return Result::InvalidChannel;

    ensureStorage(channel);
    return Result::Ok;
}

Result MemcardBackend::unmount(int channel)
{
    if (channel < 0)
        return Result::InvalidChannel;

    return Result::Ok;
}

Result MemcardBackend::probe(int channel, CardInfo& info)
{
    if (channel < 0)
        return Result::InvalidChannel;

    info.capacityBytes = 16 * 1024 * 1024;
    info.sectorSizeBytes = 8192;
    info.freeBytes = 8 * 1024 * 1024;
    info.freeFiles = 127;
    info.serialNumber = 0x5450504353415645ULL;

    return Result::Ok;
}

Result MemcardBackend::format(int channel)
{
    if (channel < 0)
        return Result::InvalidChannel;

    return Result::Ok;
}

Result MemcardBackend::open(int channel, std::string_view name, File& file)
{
    if (name.empty())
        return Result::InvalidArgument;

    const std::string path = resolveGciPath(channel, name);
    if (path.empty())
        return Result::Unsupported;

    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return Result::NoFile;

    std::fseek(f, 0, SEEK_END);
    const long fileSize = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);

    const size_t hdrLen = headerSize();

    if (fileSize < static_cast<long>(hdrLen)) {
        std::fclose(f);
        return Result::CorruptData;
    }

    u8 header[kGciHeaderSize] = {};
    if (hdrLen > 0) {
        if (std::fread(header, 1, hdrLen, f) != hdrLen) {
            std::fclose(f);
            return Result::IoError;
        }

        if (!isRecognizedHeader(header)) {
            std::fclose(f);
            return Result::CorruptData;
        }
    }

    const size_t payloadSize = static_cast<size_t>(fileSize) - hdrLen;
    std::vector<u8> payload(payloadSize);

    if (payloadSize > 0 &&
        std::fread(payload.data(), 1, payloadSize, f) != payloadSize) {
        std::fclose(f);
        return Result::IoError;
    }

    std::fclose(f);

    swapToNative(payload.data(), payload.size());

    file.channel = channel;
    file.gciPath = path;
    file.cardName = std::string(name);
    file.data = std::move(payload);
    file.size = file.data.size();
    file.dirty = false;
    file.handle = nullptr;

    // Reconstruct directory / presentation fields from the GCI header (big-endian).
    std::memcpy(file.gameName, header, 4);
    std::memcpy(file.company, header + 4, 2);
    file.bannerFormat = header[0x07];
    file.time = (static_cast<u32>(header[0x28]) << 24) |
                (static_cast<u32>(header[0x29]) << 16) |
                (static_cast<u32>(header[0x2A]) << 8) |
                static_cast<u32>(header[0x2B]);
    file.iconAddr = (static_cast<u32>(header[0x2C]) << 24) |
                    (static_cast<u32>(header[0x2D]) << 16) |
                    (static_cast<u32>(header[0x2E]) << 8) |
                    static_cast<u32>(header[0x2F]);
    file.iconFormat = static_cast<u16>((header[0x30] << 8) | header[0x31]);
    file.iconSpeed = static_cast<u16>((header[0x32] << 8) | header[0x33]);
    file.commentAddr = (static_cast<u32>(header[0x3C]) << 24) |
                       (static_cast<u32>(header[0x3D]) << 16) |
                       (static_cast<u32>(header[0x3E]) << 8) |
                       static_cast<u32>(header[0x3F]);

    return Result::Ok;
}

Result MemcardBackend::create(int channel, std::string_view name, size_t size, File& file)
{
    if (name.empty() || size == 0)
        return Result::InvalidArgument;

    const std::string path = resolveGciPath(channel, name);
    if (path.empty())
        return Result::Unsupported;

    FILE* existing = std::fopen(path.c_str(), "rb");
    if (existing) {
        std::fclose(existing);
        return Result::FileExists;
    }

    file.channel = channel;
    file.gciPath = path;
    file.cardName = std::string(name);
    file.data.assign(size, 0);
    file.size = size;
    file.dirty = true;
    file.handle = nullptr;

    prepareNewFile(file);

    return close(file);
}

Result MemcardBackend::flush(File& file)
{
    std::vector<u8> diskCopy = file.data;
    swapToDisk(diskCopy.data(), diskCopy.size());

    const size_t hdrLen = headerSize();
    u8 header[kGciHeaderSize] = {};
    if (hdrLen > 0)
        writeHeader(header, file);

    const std::string tmpPath = file.gciPath + ".tmp";

    FILE* f = std::fopen(tmpPath.c_str(), "wb");
    if (!f)
        return Result::IoError;

    bool ok = (hdrLen == 0) || std::fwrite(header, 1, hdrLen, f) == hdrLen;
    if (ok && !diskCopy.empty())
        ok = std::fwrite(diskCopy.data(), 1, diskCopy.size(), f) == diskCopy.size();
    if (ok)
        ok = std::fflush(f) == 0;

    std::fclose(f);

    if (!ok) {
        std::remove(tmpPath.c_str());
        return Result::IoError;
    }

    std::error_code ec;
    std::filesystem::rename(tmpPath, file.gciPath, ec);
#if defined(__SWITCH__)
    if (ec) {
        std::remove(file.gciPath.c_str());
        ec.clear();
        std::filesystem::rename(tmpPath, file.gciPath, ec);
    }
#endif
    if (ec) {
        std::remove(tmpPath.c_str());
        return Result::IoError;
    }

    file.dirty = false;
    onFlushed(file);
    return Result::Ok;
}

Result MemcardBackend::close(File& file)
{
    if (!file.IsOpen())
        return Result::InvalidFile;

    if (file.dirty) {
        const Result res = flush(file);
        if (res != Result::Ok)
            return res;
    }

    return Result::Ok;
}

Result MemcardBackend::read(File& file, void* dst, size_t size, size_t offset)
{
    if (!file.IsOpen() || !dst)
        return Result::InvalidFile;

    if (offset > file.data.size() || size > file.data.size() - offset)
        return Result::InvalidOffset;

    std::memcpy(dst, file.data.data() + offset, size);
    return Result::Ok;
}

Result MemcardBackend::write(File& file, const void* src, size_t size, size_t offset)
{
    if (!file.IsOpen() || !src)
        return Result::InvalidFile;

    if (offset > file.data.size() || size > file.data.size() - offset)
        return Result::InvalidOffset;

    std::memcpy(file.data.data() + offset, src, size);
    file.dirty = true;

    // Flush immediately to disk (mimics GameCube hardware behavior)
    return flush(file);
}

Result MemcardBackend::rename(int channel, std::string_view oldName, std::string_view newName)
{
    if (oldName.empty() || newName.empty())
        return Result::InvalidArgument;

    const std::string oldPath = resolveGciPath(channel, oldName);
    const std::string newPath = resolveGciPath(channel, newName);
    if (oldPath.empty() || newPath.empty())
        return Result::Unsupported;

    FILE* existingOld = std::fopen(oldPath.c_str(), "rb");
    if (!existingOld)
        return Result::NoFile;
    std::fclose(existingOld);

    FILE* existingNew = std::fopen(newPath.c_str(), "rb");
    if (existingNew) {
        std::fclose(existingNew);
        return Result::FileExists;
    }

    std::error_code ec;
    std::filesystem::rename(oldPath, newPath, ec);
    if (ec)
        return Result::IoError;

    // keep any already-open handle for this file in sync with the new name/path
    for (auto& entry : s_openFiles) {
        if (entry.used &&
            entry.file.channel == channel &&
            entry.file.cardName == oldName) {
            entry.file.cardName = std::string(newName);
            entry.file.gciPath = newPath;
        }
    }

    return Result::Ok;
}

Result MemcardBackend::remove(int channel, std::string_view name)
{
    if (name.empty())
        return Result::InvalidArgument;

    const std::string path = resolveGciPath(channel, name);
    if (path.empty())
        return Result::Unsupported;

    if (std::remove(path.c_str()) != 0)
        return Result::NoFile;

    return Result::Ok;
}

} // namespace rainfall::card
