#pragma once

#include "dolphin/card.h"
#include <dolphin/types.h>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <string>
#include <vector>

namespace rainfall::card {

inline constexpr size_t kGciHeaderSize = 0x40;

enum class Result {
    Ok,

    NoCard,
    NoFile,
    FileExists,
    NoFreeSpace,

    InvalidChannel,
    InvalidArgument,
    InvalidFile,
    InvalidOffset,
    InvalidSize,

    NotMounted,
    AlreadyMounted,
    Busy,

    IoError,
    CorruptData,
    Unsupported,

    FatalError,
};

struct CardInfo {
    size_t capacityBytes = 0;
    size_t sectorSizeBytes = 0;

    size_t freeBytes = 0;
    size_t freeFiles = 0;

    uint64_t serialNumber = 0;
};

/**
 * @brief Opaque handle for an opened memory-card file.
 *
 * The backend owns the meaning and lifetime of `handle`.
 * The CARD compatibility layer should treat this as an opaque
 * object and only pass it back to the backend.
 */
struct File {
    void* handle = nullptr;

    int channel = -1;
    size_t size = 0;

    std::string gciPath;
    std::string cardName;
    std::vector<u8> data;
    bool dirty = false;

    u8 gameName[4] = {};
    u8 company[2] = {};
    u8 bannerFormat = 0;
    u32 iconAddr = 0xFFFFFFFF;
    u16 iconFormat = 0;
    u16 iconSpeed = 0;
    u32 commentAddr = 0xFFFFFFFF;
    u32 time = 0;

    [[nodiscard]] bool IsOpen() const { return !gciPath.empty(); }
};

enum BackendPlatform {
    BACKEND_GC,
    BACKEND_WII
};

class MemcardBackend {
public:
    virtual ~MemcardBackend() = default;

    Result mount(int channel);
    static Result unmount(int channel);
    static Result probe(int channel, CardInfo& info);

    Result open(int channel, std::string_view name, File& file);
    Result create(int channel, std::string_view name, size_t size, File& file);
    Result close(File& file);

    static Result read(const File& file, void* dst, size_t size, size_t offset);
    Result write(File& file, const void* src, size_t size, size_t offset);

    Result remove(int channel, std::string_view name);
    Result format(int channel);

    void setPlatform(const BackendPlatform platform) { mPlatform = platform; }
    [[nodiscard]] BackendPlatform platform() const { return mPlatform; }
    [[nodiscard]] bool isWii() const { return mPlatform == BACKEND_WII; }
    [[nodiscard]] bool isGC()  const { return mPlatform  == BACKEND_GC; }

    void setNandRoot(std::string root) { mNandRoot = std::move(root); }

    [[nodiscard]] Result rename(std::string_view src, std::string_view dst) const;
    [[nodiscard]] Result createDirectory(std::string_view path) const;
    Result query(std::string_view path, bool& isDirectory) const;


protected:
    Result flush(File& file);

    virtual std::string resolveGciPath(int channel, std::string_view name) = 0;
    virtual bool isRecognizedHeader(const u8 header[kGciHeaderSize]) = 0;
    virtual void swapToNative(u8* data, size_t size) = 0;
    virtual void swapToDisk(u8* data, size_t size) = 0;
    virtual void writeHeader(u8 header[kGciHeaderSize], const File& file) = 0;
    virtual void prepareNewFile(File& file) { (void)file; }
    [[nodiscard]] virtual size_t headerSize() const { return kGciHeaderSize; }
    virtual void ensureStorage(const int channel) { (void)channel; }
    virtual void onFlushed(const File& file) { (void)file; }

    static u32 CalcChecksum16(const u8* data, size_t size);
    static u64 CalcChecksumGameData(const u8* data, size_t size);

private:
    BackendPlatform mPlatform = BACKEND_GC;
    std::string mNandRoot = "nand";

    [[nodiscard]] std::string resolveNandPath(std::string_view path) const;
    Result openNand(std::string_view name, File& file) const;
    Result createNand(std::string_view name, File& file);

    static Result flushNand(File& file);
    static Result writeNand(File& file, const void* src, size_t size, size_t offset);
    [[nodiscard]] Result removeNand(std::string_view name) const;
};

class NullMemcardBackend final : public MemcardBackend {
protected:
    std::string resolveGciPath(int, std::string_view) override { return {}; }
    bool isRecognizedHeader(const u8[kGciHeaderSize]) override { return false; }
    void swapToNative(u8*, size_t) override {}
    void swapToDisk(u8*, size_t) override {}
    void writeHeader(u8 header[kGciHeaderSize], const File& file) override {}
};

inline int TranslateResult(Result result) {
    switch (result) {
    case Result::Ok:
        return CARD_RESULT_READY;

    case Result::NoCard:
        return CARD_RESULT_NOCARD;

    case Result::NoFile:
        return CARD_RESULT_NOFILE;

    case Result::FileExists:
        return CARD_RESULT_EXIST;

    case Result::NoFreeSpace:
        return CARD_RESULT_INSSPACE;

    case Result::InvalidChannel:
    case Result::InvalidArgument:
    case Result::InvalidFile:
    case Result::InvalidOffset:
    case Result::InvalidSize:
        return CARD_RESULT_FATAL_ERROR;

    case Result::NotMounted:
        return CARD_RESULT_NOCARD;

    case Result::AlreadyMounted:
    case Result::Busy:
        return CARD_RESULT_BUSY;

    case Result::IoError:
        return CARD_RESULT_IOERROR;

    case Result::CorruptData:
        return CARD_RESULT_BROKEN;

    case Result::Unsupported:
    case Result::FatalError:
        return CARD_RESULT_FATAL_ERROR;
    }

    return CARD_RESULT_FATAL_ERROR;
}

void SetBackend(MemcardBackend* backend);
MemcardBackend& GetBackend();

struct OpenFile {
    bool used = false;
    File file;
};

constexpr size_t MAX_OPEN_FILES = 64;
extern OpenFile s_openFiles[MAX_OPEN_FILES];

inline int AllocateFileSlot()
{
    for (int i = 0; i < MAX_OPEN_FILES; ++i) {
        if (!s_openFiles[i].used) {
            s_openFiles[i].used = true;
            return i;
        }
    }

    return -1;
}

inline File* GetFile(int fileNo)
{
    if (fileNo < 0 || fileNo >= card::MAX_OPEN_FILES)
        return nullptr;

    if (!card::s_openFiles[fileNo].used)
        return nullptr;

    return &card::s_openFiles[fileNo].file;
}

inline void FreeFileSlot(int fileNo)
{
    if (fileNo < 0 || fileNo >= card::MAX_OPEN_FILES)
        return;

    card::s_openFiles[fileNo].used = false;
    card::s_openFiles[fileNo].file = {};
}

} // namespace rainfall::card
