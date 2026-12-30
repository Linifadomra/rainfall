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

struct CardProfile {
    u16 sizeMbits = 16;
    u16 encoding = CARD_ENCODE_ANSI;
    u64 serialNo = 0x5450504353415645ULL;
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
    u8 permission = CARD_ATTR_PUBLIC;
    u8 copyTimes = 0;
    u16 startBlock = 0;
    u32 commentAddr = 0xFFFFFFFF;
    u32 time = 0;
    u32 offsetData = 0;

    bool IsOpen() const { return !gciPath.empty(); }
};

class MemcardBackend {
public:
    virtual ~MemcardBackend() = default;

    Result mount(int channel);
    Result unmount(int channel);
    Result probe(int channel, CardInfo& info);

    Result open(int channel, std::string_view name, File& file);
    Result create(int channel, std::string_view name, size_t size, File& file);
    Result close(File& file);

    Result read(File& file, void* dst, size_t size, size_t offset);
    Result write(File& file, const void* src, size_t size, size_t offset);

    Result remove(int channel, std::string_view name);
    Result format(int channel);

protected:
    Result flush(File& file);

    // Virtual hooks invoked by the CARD runtime. All hooks except onFlushed run while
    // the internal CARD mutex is held and must not re-enter CARD* APIs.
    virtual std::string resolveGciPath(int channel, std::string_view name);
    virtual bool isRecognizedHeader(const u8 header[kGciHeaderSize]);
    virtual void swapToNative(u8* data, size_t size);
    virtual void swapToDisk(u8* data, size_t size);
    virtual void writeHeader(u8 header[kGciHeaderSize], const File& file);
    virtual void prepareNewFile(File& file) { (void)file; }
    virtual size_t headerSize() const { return kGciHeaderSize; }
    virtual void ensureStorage(int channel) { (void)channel; }
    // Invoked outside the CARD mutex after flush completes; file.data byte order is unspecified.
    virtual void onFlushed(const File& file) { (void)file; }

    // Non-empty resolveSlotDir opts a channel into 127-slot GameCube directory mode.
    virtual std::string resolveSlotDir(int channel) {
        (void)channel;
        return {};
    }
    virtual bool isCardInserted(int channel, bool isMounted) {
        (void)isMounted;
        return channel >= 0 && channel < CARD_NUM_CHANS;
    }
    virtual bool flushOnWrite() const { return true; }
    virtual void swapFileToNative(const File& file, u8* data, size_t size) {
        (void)file;
        swapToNative(data, size);
    }
    virtual void swapFileToDisk(const File& file, u8* data, size_t size) {
        (void)file;
        swapToDisk(data, size);
    }
    // Optional hook invoked on a closed file's raw disk-endian payload before atomic write-back
    // when CARDSetStatus / __CARDSetStatusEx updates directory metadata.
    // Default is a no-op (matching GameCube hardware, where status updates only touch the directory entry).
    virtual void onClosedStatusUpdate(const File& file, u32 previousOffsetData, u8* rawData, size_t size) {
        (void)file;
        (void)previousOffsetData;
        (void)rawData;
        (void)size;
    }
    // Validates raw disk-endian payload bytes during interrupted .gci.tmp recovery.
    virtual bool validateGciPayload(std::string_view cardName, const u8* payload, size_t size) {
        (void)cardName;
        (void)payload;
        (void)size;
        return true;
    }
    virtual u32 currentTimeSeconds() const;
    virtual CardProfile cardProfile(int channel) const {
        (void)channel;
        return {};
    }

    static u32 CalcChecksum16(const u8* data, size_t size);
    static u64 CalcChecksumGameData(const u8* data, size_t size);

    friend struct BackendHooks;
};

class NullMemcardBackend final : public MemcardBackend {
protected:
    bool isRecognizedHeader(const u8[kGciHeaderSize]) override { return false; }
    void writeHeader(u8 header[kGciHeaderSize], const File& file) override {
        (void)header;
        (void)file;
    }
};

inline int translateResult(Result result) {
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
        return CARD_RESULT_FATAL_ERROR;

    case Result::InvalidArgument:
        return CARD_RESULT_FATAL_ERROR;

    case Result::InvalidFile:
        return CARD_RESULT_FATAL_ERROR;

    case Result::InvalidOffset:
        return CARD_RESULT_FATAL_ERROR;

    case Result::InvalidSize:
        return CARD_RESULT_FATAL_ERROR;

    case Result::NotMounted:
        return CARD_RESULT_NOCARD;

    case Result::AlreadyMounted:
        return CARD_RESULT_BUSY;

    case Result::Busy:
        return CARD_RESULT_BUSY;

    case Result::IoError:
        return CARD_RESULT_IOERROR;

    case Result::CorruptData:
        return CARD_RESULT_BROKEN;

    case Result::Unsupported:
        return CARD_RESULT_FATAL_ERROR;

    case Result::FatalError:
        return CARD_RESULT_FATAL_ERROR;
    }

    return CARD_RESULT_FATAL_ERROR;
}

// Stop concurrent CARD calls before destroying a previously installed backend.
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
    for (int i = 0; i < static_cast<int>(MAX_OPEN_FILES); ++i) {
        if (!s_openFiles[i].used) {
            s_openFiles[i].used = true;
            return i;
        }
    }

    return -1;
}

inline File* GetFile(int fileNo)
{
    if (fileNo < 0 || fileNo >= static_cast<int>(MAX_OPEN_FILES))
        return nullptr;

    if (!card::s_openFiles[fileNo].used)
        return nullptr;

    return &card::s_openFiles[fileNo].file;
}

inline void FreeFileSlot(int fileNo)
{
    if (fileNo < 0 || fileNo >= static_cast<int>(MAX_OPEN_FILES))
        return;

    card::s_openFiles[fileNo].used = false;
    card::s_openFiles[fileNo].file = {};
}

} // namespace rainfall::card
