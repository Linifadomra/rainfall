/**
 * @file card.cpp
 * @brief Speaks to Dolphin SDK's CARD subsystem.
 */

#include "rainfall/mem/card.hpp"
#include "dolphin/card/__card.hpp"

#include <dolphin/dvd.h>
#include <dolphin/os.h>
#include <rainfall/log.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include "rainfall/utility/pc_windows.h"
#include <io.h>
#elif !defined(__SWITCH__)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace rainfall::card {

struct BackendHooks {
    static std::string resolveGciPath(MemcardBackend& b, int ch, std::string_view name) {
        return b.resolveGciPath(ch, name);
    }
    static bool isRecognizedHeader(MemcardBackend& b, const u8 h[kGciHeaderSize]) {
        return b.isRecognizedHeader(h);
    }
    static void writeHeader(MemcardBackend& b, u8 h[kGciHeaderSize], const File& f) { b.writeHeader(h, f); }
    static void prepareNewFile(MemcardBackend& b, File& f) { b.prepareNewFile(f); }
    static size_t headerSize(const MemcardBackend& b) { return b.headerSize(); }
    static void ensureStorage(MemcardBackend& b, int ch) { b.ensureStorage(ch); }
    static void onFlushed(MemcardBackend& b, const File& f) { b.onFlushed(f); }
    static std::string resolveSlotDir(MemcardBackend& b, int ch) { return b.resolveSlotDir(ch); }
    static bool isCardInserted(MemcardBackend& b, int ch, bool mounted) { return b.isCardInserted(ch, mounted); }
    static bool flushOnWrite(const MemcardBackend& b) { return b.flushOnWrite(); }
    static void swapFileToNative(MemcardBackend& b, const File& f, u8* d, size_t n) { b.swapFileToNative(f, d, n); }
    static void swapFileToDisk(MemcardBackend& b, const File& f, u8* d, size_t n) { b.swapFileToDisk(f, d, n); }
    static void onClosedStatusUpdate(MemcardBackend& b, const File& f, u32 prevOfs, u8* d, size_t n) {
        b.onClosedStatusUpdate(f, prevOfs, d, n);
    }
    static bool validateGciPayload(MemcardBackend& b, std::string_view n, const u8* p, size_t s) {
        return b.validateGciPayload(n, p, s);
    }
    static u32 currentTimeSeconds(const MemcardBackend& b) { return b.currentTimeSeconds(); }
    static CardProfile cardProfile(const MemcardBackend& b, int ch) { return b.cardProfile(ch); }
};

namespace {

constexpr u32 kSectorSize = 8192u;
constexpr u32 kSystemBlocks = 5u;
constexpr u32 kMaxCardFileSize = 0xFFFFu * kSectorSize;

struct CardLayout {
    u32 offsetBanner = 0xFFFFFFFFu;
    u32 offsetBannerTlut = 0xFFFFFFFFu;
    u32 offsetIcon[CARD_ICON_MAX] = {
        0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu,
        0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu,
    };
    u32 offsetIconTlut = 0xFFFFFFFFu;
    u32 offsetData = 0u;
};

struct DirEntry {
    bool used = false;
    bool truncated = false;
    int openCount = 0;
    std::string cardName;
    std::string gciPath;
    CARDDir dir = {};
    File openFile;

    bool isOpen() const { return openCount > 0; }
};

struct ChannelState {
    bool multiFile = false;
    bool mounted = false;
    bool hasConflict = false;
    std::string slotDir;
    s32 lastResult = CARD_RESULT_READY;
    s32 xferredBytes = 0;
    CARDCallback detachCallback = nullptr;
    std::array<DirEntry, CARD_MAX_FILE> slots = {};
};

struct CardState {
    std::mutex mutex;
    NullMemcardBackend nullBackend;
    std::atomic<MemcardBackend*> activeBackend{&nullBackend};
    std::atomic<bool> fastMode{false};
    ChannelState channels[CARD_NUM_CHANS] = {};
    int legacyOpenCount[MAX_OPEN_FILES] = {};
};

CardState& cardState() {
    static CardState* st = new CardState();
    return *st;
}

struct SlotTarget {
    File* file = nullptr;
    DirEntry* entry = nullptr;
    int legacyFileNo = -1;
    bool multiFile = false;
};

struct FreeSpace {
    u32 freeBlocks = 0;
    u32 freeFiles = 0;
};

struct PendingDetach {
    s32 chan = -1;
    CARDCallback callback = nullptr;

    void fire() const {
        if (callback && chan >= 0)
            callback(chan, CARD_RESULT_NOCARD);
    }
};

u16 readBE16(const u8* p) {
    return static_cast<u16>((static_cast<u16>(p[0]) << 8) | p[1]);
}

u32 readBE32(const u8* p) {
    return (static_cast<u32>(p[0]) << 24) |
           (static_cast<u32>(p[1]) << 16) |
           (static_cast<u32>(p[2]) << 8) |
           static_cast<u32>(p[3]);
}

void writeBE16(u8* p, u16 v) {
    p[0] = static_cast<u8>((v >> 8) & 0xFFu);
    p[1] = static_cast<u8>(v & 0xFFu);
}

void writeBE32(u8* p, u32 v) {
    p[0] = static_cast<u8>((v >> 24) & 0xFFu);
    p[1] = static_cast<u8>((v >> 16) & 0xFFu);
    p[2] = static_cast<u8>((v >> 8) & 0xFFu);
    p[3] = static_cast<u8>(v & 0xFFu);
}

#if defined(_WIN32)
std::wstring utf8ToWide(std::string_view text) {
    if (text.empty())
        return {};
    UINT codePage = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    int length = MultiByteToWideChar(
        codePage, flags, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) {
        codePage = CP_ACP;
        flags = 0;
        length = MultiByteToWideChar(
            codePage, flags, text.data(), static_cast<int>(text.size()), nullptr, 0);
    }
    if (length <= 0)
        return {};
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(codePage, flags, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}
#endif

fs::path pathFromUtf8(std::string_view utf8) {
#if defined(_WIN32)
    return fs::path(utf8ToWide(utf8));
#else
    return fs::path(std::string(utf8));
#endif
}

std::string pathToUtf8(const fs::path& path) {
#if defined(_WIN32)
    const std::wstring& wide = path.native();
    if (wide.empty())
        return {};
    const int len = WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0)
        return {};
    std::string utf8(static_cast<size_t>(len), '\0');
    if (WideCharToMultiByte(
            CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), utf8.data(), len, nullptr, nullptr) <= 0) {
        return {};
    }
    return utf8;
#else
    return path.string();
#endif
}

FILE* openFile(const std::string& path, const char* mode) {
#if defined(_WIN32)
    const std::wstring widePath = utf8ToWide(path);
    if (widePath.empty())
        return nullptr;
    const std::wstring wideMode(mode, mode + std::strlen(mode));
    return _wfopen(widePath.c_str(), wideMode.c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

bool syncFile(FILE* file) {
    if (std::fflush(file) != 0)
        return false;
#if defined(_WIN32)
    return _commit(_fileno(file)) == 0;
#elif !defined(__SWITCH__)
    return fsync(fileno(file)) == 0;
#else
    return true;
#endif
}

void syncParentDirectory(const std::string& path) {
#if !defined(_WIN32) && !defined(__SWITCH__)
    const size_t slash = path.find_last_of('/');
    const std::string directory = slash == std::string::npos ? "." : (slash == 0 ? "/" : path.substr(0, slash));
    const int fd = ::open(directory.c_str(), O_RDONLY);
    if (fd >= 0) {
        fsync(fd);
        ::close(fd);
    }
#else
    (void)path;
#endif
}

bool removeFile(const std::string& path) {
#if defined(_WIN32)
    const std::wstring widePath = utf8ToWide(path);
    return !widePath.empty() && _wremove(widePath.c_str()) == 0;
#else
    return std::remove(path.c_str()) == 0;
#endif
}

bool replaceFile(const std::string& from, const std::string& to) {
#if defined(_WIN32)
    const std::wstring wideFrom = utf8ToWide(from);
    const std::wstring wideTo = utf8ToWide(to);
    if (wideFrom.empty() || wideTo.empty())
        return false;
    return MoveFileExW(wideFrom.c_str(), wideTo.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    std::error_code ec;
    fs::rename(from, to, ec);
#if defined(__SWITCH__)
    if (ec) {
        std::remove(to.c_str());
        ec.clear();
        fs::rename(from, to, ec);
    }
#endif
    if (ec)
        return false;
    syncParentDirectory(to);
    return true;
#endif
}

bool filesEquivalent(const std::string& a, const std::string& b) {
    if (a == b)
        return true;
    const fs::path pa = pathFromUtf8(a);
    const fs::path pb = pathFromUtf8(b);
    if (pa.empty() || pb.empty())
        return false;
    std::error_code ec;
    return fs::equivalent(pa, pb, ec) && !ec;
}

bool endsWithIgnoreCase(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size())
        return false;
    const size_t start = s.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        const unsigned char a = static_cast<unsigned char>(s[start + i]);
        const unsigned char b = static_cast<unsigned char>(suffix[i]);
        if (std::tolower(a) != std::tolower(b))
            return false;
    }
    return true;
}

std::string toLowerAscii(std::string_view s) {
    std::string out(s.size(), '\0');
    for (size_t i = 0; i < s.size(); ++i)
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
    return out;
}

bool isValidChannel(s32 chan) {
    return chan >= 0 && chan < CARD_NUM_CHANS;
}

s32 validateCardFileName(const char* name, std::string_view& out) {
    if (!name)
        return CARD_RESULT_FATAL_ERROR;
    size_t len = 0;
    while (len <= CARD_FILENAME_MAX && name[len] != '\0')
        ++len;
    if (len == 0 || len > CARD_FILENAME_MAX)
        return CARD_RESULT_NAMETOOLONG;
    const std::string_view sv(name, len);
    if (sv == "." || sv == "..")
        return CARD_RESULT_NAMETOOLONG;
    for (char c : sv) {
        if (c == '/' || c == '\\')
            return CARD_RESULT_NAMETOOLONG;
    }
    out = sv;
    return CARD_RESULT_READY;
}

std::string extractDirFileName(const u8 raw[CARD_FILENAME_MAX]) {
    size_t len = 0;
    while (len < CARD_FILENAME_MAX && raw[len] != 0)
        ++len;
    return std::string(reinterpret_cast<const char*>(raw), len);
}

bool isWindowsReservedStem(std::string_view stem) {
    const size_t dot = stem.find('.');
    const std::string_view base = (dot == std::string_view::npos) ? stem : stem.substr(0, dot);
    const std::string lower = toLowerAscii(base);
    static constexpr const char* kReserved[] = {
        "con",  "prn",  "aux",  "nul",
        "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
        "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9",
    };
    for (const char* name : kReserved) {
        if (lower == name)
            return true;
    }
    return false;
}

std::string sanitizeHostStem(std::string_view cardName) {
    std::string stem;
    stem.reserve(cardName.size() + 4);
    for (unsigned char c : cardName) {
        const bool bad = c < 0x20u || c >= 0x7Fu ||
                         c == '/' || c == '\\' || c == ':' || c == '*' ||
                         c == '?' || c == '"' || c == '<' || c == '>' || c == '|';
        if (bad) {
            char hex[4];
            std::snprintf(hex, sizeof(hex), "_%02X", static_cast<unsigned int>(c));
            stem += hex;
        } else {
            stem.push_back(static_cast<char>(c));
        }
    }
    for (size_t i = stem.size(); i > 0 && (stem[i - 1] == ' ' || stem[i - 1] == '.'); --i)
        stem[i - 1] = '_';
    if (stem.empty())
        stem = "_file";
    if (isWindowsReservedStem(stem))
        stem.insert(stem.begin(), '_');
    return stem;
}

std::string makeUniqueSlotGciPathLocked(const ChannelState& ch, std::string_view cardName,
                                        s32 excludeSlot = -1, const std::string& excludePath = {}) {
    const fs::path dir = pathFromUtf8(ch.slotDir);
    const std::string baseStem = sanitizeHostStem(cardName);

    auto pathTaken = [&](const std::string& candidateUtf8) -> bool {
        const bool matchesExcluded =
            !excludePath.empty() &&
            (candidateUtf8 == excludePath || filesEquivalent(candidateUtf8, excludePath));
        const std::string candLower = toLowerAscii(candidateUtf8);
        for (s32 i = 0; i < CARD_MAX_FILE; ++i) {
            if (i == excludeSlot || !ch.slots[i].used || ch.slots[i].gciPath.empty())
                continue;
            const std::string& other = ch.slots[i].gciPath;
#if defined(_WIN32)
            if (toLowerAscii(other) == candLower)
                return true;
#else
            if (other == candidateUtf8 || filesEquivalent(other, candidateUtf8))
                return true;
#endif
        }
        std::error_code ec;
        if (fs::exists(pathFromUtf8(candidateUtf8), ec) && !ec)
            return !matchesExcluded;
        return false;
    };

    std::string candidate = pathToUtf8(dir / (baseStem + ".gci"));
    if (!pathTaken(candidate))
        return candidate;

    for (u32 suffix = 1; suffix < 10000u; ++suffix) {
        candidate = pathToUtf8(dir / (baseStem + "_" + std::to_string(suffix) + ".gci"));
        if (!pathTaken(candidate))
            return candidate;
    }
    return {};
}

u32 bytesToBlocks(size_t bytes) {
    return static_cast<u32>((bytes / kSectorSize) + ((bytes % kSectorSize) != 0 ? 1u : 0u));
}

u32 totalUserBlocks(u16 mbits) {
    const u32 total = static_cast<u32>(mbits) * 16u;
    return total > kSystemBlocks ? (total - kSystemBlocks) : 0u;
}

CardLayout computeLayout(u8 bannerFormat, u32 iconAddr, u16 iconFormat) {
    CardLayout layout;
    if (iconAddr == 0xFFFFFFFFu)
        return layout;

    u32 offset = iconAddr;
    const u8 bannerType = static_cast<u8>(bannerFormat & CARD_STAT_BANNER_MASK);
    if (bannerType == CARD_STAT_BANNER_C8) {
        layout.offsetBanner = offset;
        offset += CARD_BANNER_WIDTH * CARD_BANNER_HEIGHT;
        layout.offsetBannerTlut = offset;
        offset += 2u * 256u;
    } else if (bannerType == CARD_STAT_BANNER_RGB5A3) {
        layout.offsetBanner = offset;
        offset += 2u * CARD_BANNER_WIDTH * CARD_BANNER_HEIGHT;
    }

    bool hasSharedPalette = false;
    for (int i = 0; i < CARD_ICON_MAX; ++i) {
        const u16 iconType = static_cast<u16>((iconFormat >> (2 * i)) & CARD_STAT_ICON_MASK);
        if (iconType == CARD_STAT_ICON_C8) {
            layout.offsetIcon[i] = offset;
            offset += CARD_ICON_WIDTH * CARD_ICON_HEIGHT;
            hasSharedPalette = true;
        } else if (iconType == CARD_STAT_ICON_RGB5A3) {
            layout.offsetIcon[i] = offset;
            offset += 2u * CARD_ICON_WIDTH * CARD_ICON_HEIGHT;
        } else if (iconType == CARD_STAT_ICON_MASK) {
            layout.offsetIcon[i] = offset;
            offset += CARD_ICON_WIDTH * CARD_ICON_HEIGHT + 2u * 256u;
        }
    }
    if (hasSharedPalette) {
        layout.offsetIconTlut = offset;
        offset += 2u * 256u;
    }

    layout.offsetData = offset;
    return layout;
}

CardLayout computeLayout(const CARDDir& dir) {
    return computeLayout(dir.bannerFormat, dir.iconAddr, dir.iconFormat);
}

CardLayout computeLayout(const File& file) {
    return computeLayout(file.bannerFormat, file.iconAddr, file.iconFormat);
}

void decodeDirFromHeader(const u8 header[kGciHeaderSize], CARDDir& dir) {
    dir = {};
    std::memcpy(dir.gameName, header + 0x00, 4);
    std::memcpy(dir.company, header + 0x04, 2);
    dir._padding0 = header[0x06];
    dir.bannerFormat = header[0x07];
    std::memcpy(dir.fileName, header + 0x08, CARD_FILENAME_MAX);
    dir.time = readBE32(header + 0x28);
    dir.iconAddr = readBE32(header + 0x2C);
    dir.iconFormat = readBE16(header + 0x30);
    dir.iconSpeed = readBE16(header + 0x32);
    dir.permission = header[0x34];
    dir.copyTimes = header[0x35];
    dir.startBlock = readBE16(header + 0x36);
    dir.length = readBE16(header + 0x38);
    std::memcpy(dir._padding1, header + 0x3A, 2);
    dir.commentAddr = readBE32(header + 0x3C);
}

void encodeHeaderFromFile(u8 header[kGciHeaderSize], const File& file) {
    std::memset(header, 0, kGciHeaderSize);
    std::memcpy(header + 0x00, file.gameName, 4);
    std::memcpy(header + 0x04, file.company, 2);
    header[0x06] = 0xFFu;
    header[0x07] = file.bannerFormat;

    const size_t nameLen = (std::min)(file.cardName.size(), static_cast<size_t>(CARD_FILENAME_MAX));
    std::memcpy(header + 0x08, file.cardName.data(), nameLen);

    writeBE32(header + 0x28, file.time);
    writeBE32(header + 0x2C, file.iconAddr);
    writeBE16(header + 0x30, file.iconFormat);
    writeBE16(header + 0x32, file.iconSpeed);
    header[0x34] = file.permission;
    header[0x35] = file.copyTimes;
    writeBE16(header + 0x36, file.startBlock);
    writeBE16(header + 0x38, static_cast<u16>(bytesToBlocks(file.size)));
    writeBE16(header + 0x3A, 0xFFFFu);
    writeBE32(header + 0x3C, file.commentAddr);
}

void syncFileFromDir(File& file, const CARDDir& dir) {
    std::memcpy(file.gameName, dir.gameName, 4);
    std::memcpy(file.company, dir.company, 2);
    file.bannerFormat = dir.bannerFormat;
    file.time = dir.time;
    file.iconAddr = dir.iconAddr;
    file.iconFormat = dir.iconFormat;
    file.iconSpeed = dir.iconSpeed;
    file.permission = dir.permission;
    file.copyTimes = dir.copyTimes;
    file.startBlock = dir.startBlock;
    file.commentAddr = dir.commentAddr;
    file.offsetData = computeLayout(dir).offsetData;
}

void syncDirFromFile(CARDDir& dir, const File& file) {
    std::memset(&dir, 0, sizeof(dir));
    std::memcpy(dir.gameName, file.gameName, 4);
    std::memcpy(dir.company, file.company, 2);
    dir._padding0 = 0xFFu;
    dir.bannerFormat = file.bannerFormat;
    const size_t nameLen = (std::min)(file.cardName.size(), static_cast<size_t>(CARD_FILENAME_MAX));
    std::memcpy(dir.fileName, file.cardName.data(), nameLen);
    dir.time = file.time;
    dir.iconAddr = file.iconAddr;
    dir.iconFormat = file.iconFormat;
    dir.iconSpeed = file.iconSpeed;
    dir.permission = file.permission;
    dir.copyTimes = file.copyTimes;
    dir.startBlock = file.startBlock;
    dir.length = static_cast<u16>(bytesToBlocks(file.size));
    dir._padding1[0] = 0xFFu;
    dir._padding1[1] = 0xFFu;
    dir.commentAddr = file.commentAddr;
}

void populateStatFromDir(const CARDDir& dir, u32 byteLength, CARDStat* stat) {
    std::memset(stat, 0, sizeof(*stat));
    std::memcpy(stat->fileName, dir.fileName, CARD_FILENAME_MAX);
    stat->length = byteLength;
    stat->time = dir.time;
    std::memcpy(stat->gameName, dir.gameName, 4);
    std::memcpy(stat->company, dir.company, 2);
    stat->bannerFormat = dir.bannerFormat;
    stat->iconAddr = dir.iconAddr;
    stat->iconFormat = dir.iconFormat;
    stat->iconSpeed = dir.iconSpeed;
    stat->commentAddr = dir.commentAddr;

    const CardLayout layout = computeLayout(dir);
    stat->offsetBanner = layout.offsetBanner;
    stat->offsetBannerTlut = layout.offsetBannerTlut;
    for (int i = 0; i < CARD_ICON_MAX; ++i)
        stat->offsetIcon[i] = layout.offsetIcon[i];
    stat->offsetIconTlut = layout.offsetIconTlut;
    stat->offsetData = layout.offsetData;
}

void clearChannelSlotsLocked(ChannelState& ch) {
    for (auto& slot : ch.slots)
        slot = DirEntry{};
    ch.hasConflict = false;
}

void clearLegacyOpenFilesLocked(CardState& st, s32 chan) {
    for (size_t i = 0; i < MAX_OPEN_FILES; ++i) {
        if (s_openFiles[i].used && s_openFiles[i].file.channel == chan) {
            s_openFiles[i].used = false;
            s_openFiles[i].file = {};
            st.legacyOpenCount[i] = 0;
        }
    }
}

void forceUnmountLocked(ChannelState& ch) {
    ch.mounted = false;
    clearChannelSlotsLocked(ch);
    ch.detachCallback = nullptr;
}

void resetAllStateLocked(CardState& st) {
    for (s32 c = 0; c < CARD_NUM_CHANS; ++c) {
        auto& ch = st.channels[c];
        ch.multiFile = false;
        forceUnmountLocked(ch);
        ch.slotDir.clear();
        ch.lastResult = CARD_RESULT_READY;
        ch.xferredBytes = 0;
    }
    for (size_t i = 0; i < MAX_OPEN_FILES; ++i) {
        s_openFiles[i].used = false;
        s_openFiles[i].file = {};
        st.legacyOpenCount[i] = 0;
    }
    st.fastMode.store(false, std::memory_order_release);
}

s32 recordResultLocked(CardState& st, s32 chan, s32 res) {
    if (isValidChannel(chan))
        st.channels[chan].lastResult = res;
    return res;
}

void notifyFlushed(MemcardBackend* backend, const std::optional<File>& flushed) {
    if (backend && flushed.has_value())
        BackendHooks::onFlushed(*backend, *flushed);
}

void notifyFlushedList(MemcardBackend* backend, const std::vector<File>& flushed) {
    if (!backend)
        return;
    for (const auto& snap : flushed)
        BackendHooks::onFlushed(*backend, snap);
}

bool readFileBytes(const std::string& path, std::vector<u8>& out) {
    FILE* f = openFile(path, "rb");
    if (!f)
        return false;
    std::error_code ec;
    const uintmax_t fileSize = fs::file_size(pathFromUtf8(path), ec);
    const uintmax_t maxBytes = static_cast<uintmax_t>(kGciHeaderSize) + kMaxCardFileSize;
    if (ec || fileSize > maxBytes || fileSize > static_cast<uintmax_t>((std::numeric_limits<size_t>::max)())) {
        std::fclose(f);
        return false;
    }
    out.resize(static_cast<size_t>(fileSize));
    const bool ok = out.empty() || std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

bool collectDirectoryFiles(const fs::path& dir, std::vector<fs::path>& out) {
    out.clear();
    std::error_code ec;
    fs::directory_iterator it(dir, ec);
    if (ec)
        return false;
    for (; it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code fileEc;
        if (it->is_regular_file(fileEc) && !fileEc)
            out.push_back(it->path());
    }
    return !ec;
}

s32 findSlotByNameLocked(const ChannelState& ch, std::string_view name) {
    for (int i = 0; i < CARD_MAX_FILE; ++i) {
        if (ch.slots[i].used && ch.slots[i].cardName == name)
            return i;
    }
    return -1;
}

s32 findFreeSlotLocked(const ChannelState& ch) {
    for (int i = 0; i < CARD_MAX_FILE; ++i) {
        if (!ch.slots[i].used)
            return i;
    }
    return -1;
}

FreeSpace computeFreeSpaceLocked(const ChannelState& ch, u16 sizeMbits, bool countUsed) {
    u32 usedBlocks = 0;
    u32 usedFiles = 0;
    if (countUsed) {
        for (const auto& slot : ch.slots) {
            if (!slot.used)
                continue;
            ++usedFiles;
            if (!slot.truncated)
                usedBlocks += slot.dir.length;
        }
    }
    const u32 totalBlocks = totalUserBlocks(sizeMbits);
    FreeSpace out;
    out.freeBlocks = totalBlocks > usedBlocks ? (totalBlocks - usedBlocks) : 0u;
    out.freeFiles = CARD_MAX_FILE > static_cast<int>(usedFiles) ? (CARD_MAX_FILE - usedFiles) : 0u;
    return out;
}

bool anySlotOpenLocked(const ChannelState& ch) {
    for (const auto& slot : ch.slots) {
        if (slot.used && slot.isOpen())
            return true;
    }
    return false;
}

Result readFileData(File& file, void* dst, size_t size, size_t offset) {
    if (!file.IsOpen() || !dst)
        return Result::InvalidFile;
    if (offset > file.data.size() || size > file.data.size() - offset)
        return Result::InvalidOffset;
    if (size > 0)
        std::memcpy(dst, file.data.data() + offset, size);
    return Result::Ok;
}

s32 deleteDirSlotLocked(DirEntry& entry) {
    std::error_code ec;
    if (entry.gciPath.empty() || !fs::exists(pathFromUtf8(entry.gciPath), ec)) {
        if (ec)
            return CARD_RESULT_IOERROR;
        entry = DirEntry{};
        return CARD_RESULT_NOFILE;
    }
    if (!removeFile(entry.gciPath))
        return CARD_RESULT_IOERROR;
    entry = DirEntry{};
    return CARD_RESULT_READY;
}

void reloadSlotDirHeaderFromDisk(DirEntry& entry) {
    if (entry.gciPath.empty())
        return;
    FILE* f = openFile(entry.gciPath, "rb");
    if (!f)
        return;
    u8 header[kGciHeaderSize] = {};
    const size_t got = std::fread(header, 1, kGciHeaderSize, f);
    std::fclose(f);
    if (got == kGciHeaderSize)
        decodeDirFromHeader(header, entry.dir);
}

Result readGciFile(MemcardBackend& backend, int channel, std::string_view cardName,
                   const std::string& path, File& file, bool skipSwap) {
    const std::string nameCopy(cardName);
    const std::string pathCopy(path);
    if (nameCopy.empty())
        return Result::InvalidArgument;
    if (pathCopy.empty())
        return Result::Unsupported;

    FILE* f = openFile(pathCopy, "rb");
    if (!f)
        return Result::NoFile;

    std::error_code ec;
    const uintmax_t fileSizeU64 = fs::file_size(pathFromUtf8(pathCopy), ec);
    const uintmax_t maxBytes = static_cast<uintmax_t>(kGciHeaderSize) + kMaxCardFileSize;
    if (ec || fileSizeU64 > maxBytes || fileSizeU64 > static_cast<uintmax_t>((std::numeric_limits<size_t>::max)())) {
        std::fclose(f);
        return Result::IoError;
    }

    const size_t fileSize = static_cast<size_t>(fileSizeU64);
    const size_t hdrLen = BackendHooks::headerSize(backend);
    if (hdrLen > kGciHeaderSize) {
        std::fclose(f);
        return Result::InvalidSize;
    }
    if (fileSize < hdrLen) {
        std::fclose(f);
        return Result::CorruptData;
    }

    u8 header[kGciHeaderSize] = {};
    if (hdrLen > 0) {
        if (std::fread(header, 1, hdrLen, f) != hdrLen) {
            std::fclose(f);
            return Result::IoError;
        }
        if (!BackendHooks::isRecognizedHeader(backend, header)) {
            std::fclose(f);
            return Result::CorruptData;
        }
    }

    const size_t payloadSize = fileSize - hdrLen;
    std::vector<u8> payload(payloadSize);
    if (payloadSize > 0 && std::fread(payload.data(), 1, payloadSize, f) != payloadSize) {
        std::fclose(f);
        return Result::IoError;
    }
    std::fclose(f);

    File loaded;
    loaded.channel = channel;
    loaded.size = payload.size();
    loaded.gciPath = pathCopy;
    loaded.cardName = nameCopy;
    loaded.permission = CARD_ATTR_PUBLIC;
    if (hdrLen == kGciHeaderSize) {
        CARDDir dir = {};
        decodeDirFromHeader(header, dir);
        syncFileFromDir(loaded, dir);
        const std::string headerName = extractDirFileName(dir.fileName);
        if (!headerName.empty())
            loaded.cardName = headerName;
    }

    if (!skipSwap && !payload.empty())
        BackendHooks::swapFileToNative(backend, loaded, payload.data(), payload.size());

    loaded.data = std::move(payload);
    loaded.dirty = false;
    file = std::move(loaded);
    return Result::Ok;
}

Result writeGciFile(MemcardBackend& backend, File& file, bool skipSwap) {
    if (file.gciPath.empty())
        return Result::InvalidFile;

    BackendHooks::ensureStorage(backend, file.channel);

    const size_t hdrLen = BackendHooks::headerSize(backend);
    if (hdrLen > kGciHeaderSize)
        return Result::InvalidSize;

    const std::string tmpPath = file.gciPath + ".tmp";
    FILE* f = openFile(tmpPath, "wb");
    if (!f)
        return Result::IoError;

    u8 header[kGciHeaderSize] = {};
    if (hdrLen > 0)
        BackendHooks::writeHeader(backend, header, file);

    std::vector<u8> diskCopy = file.data;
    if (!skipSwap && !diskCopy.empty())
        BackendHooks::swapFileToDisk(backend, file, diskCopy.data(), diskCopy.size());

    bool ok = (hdrLen == 0) || (std::fwrite(header, 1, hdrLen, f) == hdrLen);
    if (ok && !diskCopy.empty())
        ok = (std::fwrite(diskCopy.data(), 1, diskCopy.size(), f) == diskCopy.size());
    if (ok)
        ok = syncFile(f);

    const int closeRes = std::fclose(f);
    if (!ok || closeRes != 0) {
        removeFile(tmpPath);
        return Result::IoError;
    }

    if (!replaceFile(tmpPath, file.gciPath)) {
        removeFile(tmpPath);
        return Result::IoError;
    }

    file.dirty = false;
    return Result::Ok;
}

Result createGciFile(MemcardBackend& backend, int channel, std::string_view name,
                     const std::string& path, size_t size, File& file) {
    if (name.empty() || size == 0)
        return Result::InvalidArgument;
    if (size > kMaxCardFileSize)
        return Result::InvalidSize;
    if (path.empty())
        return Result::Unsupported;

    if (FILE* existing = openFile(path, "rb")) {
        std::fclose(existing);
        return Result::FileExists;
    }

    BackendHooks::ensureStorage(backend, channel);

    File created;
    created.channel = channel;
    created.size = size;
    created.gciPath = path;
    created.cardName = std::string(name);
    created.data.assign(size, 0);
    created.dirty = true;
    created.permission = CARD_ATTR_PUBLIC;
    created.iconAddr = 0xFFFFFFFFu;
    created.commentAddr = 0xFFFFFFFFu;
    created.time = BackendHooks::currentTimeSeconds(backend);

    if (const DVDDiskID* diskId = DVDGetCurrentDiskID()) {
        std::memcpy(created.gameName, diskId->gameName, 4);
        std::memcpy(created.company, diskId->company, 2);
    }

    BackendHooks::prepareNewFile(backend, created);
    created.offsetData = computeLayout(created).offsetData;

    const Result res = writeGciFile(backend, created, false);
    if (res != Result::Ok)
        return res;

    file = std::move(created);
    return Result::Ok;
}

Result writeFileData(MemcardBackend& backend, File& file, const void* src,
                     size_t size, size_t offset, bool& outFlushed) {
    outFlushed = false;
    if (!file.IsOpen() || !src)
        return Result::InvalidFile;
    if (offset > file.data.size() || size > file.data.size() - offset)
        return Result::InvalidOffset;

    std::vector<u8> backup;
    const u32 prevTime = file.time;
    const bool prevDirty = file.dirty;
    const bool immediate = BackendHooks::flushOnWrite(backend);
    if (immediate && size > 0) {
        backup.assign(file.data.begin() + static_cast<std::ptrdiff_t>(offset),
                      file.data.begin() + static_cast<std::ptrdiff_t>(offset + size));
    }

    if (size > 0)
        std::memcpy(file.data.data() + offset, src, size);
    file.time = BackendHooks::currentTimeSeconds(backend);
    file.dirty = true;

    if (immediate) {
        const Result res = writeGciFile(backend, file, false);
        if (res != Result::Ok) {
            if (!backup.empty())
                std::memcpy(file.data.data() + offset, backup.data(), backup.size());
            file.time = prevTime;
            file.dirty = prevDirty;
            return res;
        }
        outFlushed = true;
    }
    return Result::Ok;
}

void flushDirtyFileLocked(MemcardBackend& backend, File& file, std::vector<File>& flushed, s32& firstError) {
    if (!file.dirty)
        return;
    const Result r = writeGciFile(backend, file, false);
    if (r == Result::Ok)
        flushed.push_back(file);
    else if (firstError == CARD_RESULT_READY)
        firstError = translateResult(r);
}

bool isValidGciBlob(MemcardBackend& backend, const std::vector<u8>& bytes, std::string& outName) {
    if (bytes.size() < kGciHeaderSize)
        return false;
    if (!BackendHooks::isRecognizedHeader(backend, bytes.data()))
        return false;
    CARDDir dir = {};
    decodeDirFromHeader(bytes.data(), dir);
    outName = extractDirFileName(dir.fileName);
    std::string_view validName;
    if (validateCardFileName(outName.c_str(), validName) != CARD_RESULT_READY)
        return false;
    if (dir.length == 0)
        return false;
    const size_t payloadSize = bytes.size() - kGciHeaderSize;
    const uintmax_t expectedSize = static_cast<uintmax_t>(dir.length) * kSectorSize;
    if (static_cast<uintmax_t>(payloadSize) != expectedSize)
        return false;
    return BackendHooks::validateGciPayload(backend, outName, bytes.data() + kGciHeaderSize, payloadSize);
}

bool recoverTmpFilesLocked(MemcardBackend& backend, s32 chan, const fs::path& dirPath) {
    std::vector<fs::path> entries;
    if (!collectDirectoryFiles(dirPath, entries))
        return false;
    std::sort(entries.begin(), entries.end());

    for (const auto& path : entries) {
        const std::string fn = pathToUtf8(path.filename());
        if (fn.size() <= 8 || !endsWithIgnoreCase(fn, ".gci.tmp"))
            continue;
        const std::string tmpUtf8 = pathToUtf8(path);
        if (tmpUtf8.empty())
            continue;
        std::vector<u8> tmpBytes;
        std::string tmpName;
        if (!readFileBytes(tmpUtf8, tmpBytes) || !isValidGciBlob(backend, tmpBytes, tmpName)) {
            removeFile(tmpUtf8);
            continue;
        }

        const std::string finalUtf8 = tmpUtf8.substr(0, tmpUtf8.size() - 4);
        std::error_code exEc;
        if (fs::exists(pathFromUtf8(finalUtf8), exEc) && !exEc) {
            std::vector<u8> existingBytes;
            std::string existingName;
            if (readFileBytes(finalUtf8, existingBytes) &&
                isValidGciBlob(backend, existingBytes, existingName)) {
                removeFile(tmpUtf8);
                continue;
            }
        }

        if (replaceFile(tmpUtf8, finalUtf8)) {
            rainfall::logging::warn("card", "slot %s: recovered interrupted save '%s'",
                                    chan == 0 ? "A" : "B", finalUtf8.c_str());
        }
    }
    return true;
}

bool scanSlotFilesLocked(MemcardBackend& backend, ChannelState& ch, s32 chan, const fs::path& dirPath) {
    clearChannelSlotsLocked(ch);

    std::error_code dirEc;
    if (!fs::is_directory(dirPath, dirEc) || dirEc)
        return false;

    std::vector<fs::path> entries;
    if (!collectDirectoryFiles(dirPath, entries))
        return false;
    std::sort(entries.begin(), entries.end());

    std::map<std::string, std::vector<std::string>> nameToPaths;
    std::vector<DirEntry> scanned;
    for (const auto& path : entries) {
        const std::string fn = pathToUtf8(path.filename());
        if (fn.size() <= 4 || !endsWithIgnoreCase(fn, ".gci"))
            continue;
        const std::string fullUtf8 = pathToUtf8(path);
        if (fullUtf8.empty())
            continue;
        std::error_code szEc;
        const uintmax_t fileSize = fs::file_size(path, szEc);
        if (szEc)
            continue;

        DirEntry entry;
        entry.used = true;
        entry.gciPath = fullUtf8;
        if (fileSize < kGciHeaderSize) {
            entry.truncated = true;
            std::string stem = pathToUtf8(path.stem());
            if (stem.empty())
                continue;
            if (stem.size() > CARD_FILENAME_MAX)
                stem.resize(CARD_FILENAME_MAX);
            entry.cardName = stem;
            std::memcpy(entry.dir.fileName, entry.cardName.data(), entry.cardName.size());
            entry.dir.length = 0;
        } else {
            FILE* f = openFile(fullUtf8, "rb");
            if (!f)
                continue;
            u8 header[kGciHeaderSize] = {};
            const size_t got = std::fread(header, 1, kGciHeaderSize, f);
            std::fclose(f);
            if (got != kGciHeaderSize)
                continue;

            decodeDirFromHeader(header, entry.dir);
            entry.cardName = extractDirFileName(entry.dir.fileName);
            if (entry.cardName.empty()) {
                std::string stem = pathToUtf8(path.stem());
                if (stem.empty())
                    continue;
                if (stem.size() > CARD_FILENAME_MAX)
                    stem.resize(CARD_FILENAME_MAX);
                entry.cardName = stem;
                entry.truncated = true;
            } else {
                const uintmax_t payloadBytes = fileSize - kGciHeaderSize;
                if (!BackendHooks::isRecognizedHeader(backend, header) || entry.dir.length == 0 ||
                    payloadBytes != static_cast<uintmax_t>(entry.dir.length) * kSectorSize) {
                    entry.truncated = true;
                }
            }
        }

        nameToPaths[entry.cardName].push_back(fullUtf8);
        scanned.push_back(std::move(entry));
    }

    for (const auto& [internalName, paths] : nameToPaths) {
        if (paths.size() >= 2u) {
            rainfall::logging::error("card",
                                     "slot %s: duplicate internal GCI fileName '%s' in %zu files; refusing mount",
                                     chan == 0 ? "A" : "B", internalName.c_str(), paths.size());
            ch.hasConflict = true;
        }
    }
    if (ch.hasConflict)
        return true;

    int slotIdx = 0;
    for (auto& e : scanned) {
        if (slotIdx >= CARD_MAX_FILE)
            break;
        ch.slots[slotIdx++] = std::move(e);
    }
    return true;
}

bool prepareChannelLocked(CardState& st, MemcardBackend& backend, s32 chan,
                          bool& outInserted, bool& outMultiFile, PendingDetach& outDetach) {
    auto& ch = st.channels[chan];
    if (!ch.mounted) {
        ch.slotDir = BackendHooks::resolveSlotDir(backend, chan);
        ch.multiFile = !ch.slotDir.empty();
    }
    outMultiFile = ch.multiFile;
    outInserted = BackendHooks::isCardInserted(backend, chan, ch.mounted);
    if (ch.mounted && !outInserted) {
        if (ch.detachCallback) {
            outDetach.chan = chan;
            outDetach.callback = ch.detachCallback;
        }
        forceUnmountLocked(ch);
        if (!ch.multiFile)
            clearLegacyOpenFilesLocked(st, chan);
        recordResultLocked(st, chan, CARD_RESULT_NOCARD);
    }
    return outInserted && (!outMultiFile || ch.mounted);
}

s32 resolveSlotTargetLocked(CardState& st, MemcardBackend& backend, s32 chan, s32 fileNo,
                            bool requireOpen, SlotTarget& out, PendingDetach& outDetach) {
    out = {};
    if (!isValidChannel(chan))
        return CARD_RESULT_FATAL_ERROR;

    bool inserted = false;
    bool multiFile = false;
    if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, outDetach))
        return CARD_RESULT_NOCARD;

    if (multiFile) {
        if (fileNo < 0 || fileNo >= CARD_MAX_FILE)
            return CARD_RESULT_NOFILE;
        DirEntry& entry = st.channels[chan].slots[fileNo];
        if (!entry.used)
            return CARD_RESULT_NOFILE;
        if (requireOpen && !entry.isOpen())
            return CARD_RESULT_NOFILE;
        out.entry = &entry;
        out.file = entry.isOpen() ? &entry.openFile : nullptr;
        out.multiFile = true;
        return CARD_RESULT_READY;
    }

    File* file = GetFile(fileNo);
    if (!file || file->channel != chan)
        return CARD_RESULT_NOFILE;
    out.file = file;
    out.legacyFileNo = fileNo;
    out.multiFile = false;
    return CARD_RESULT_READY;
}

s32 mountChannelLocked(CardState& st, MemcardBackend& backend, s32 chan, CARDCallback detachCallback,
                       PendingDetach& detach) {
    auto& ch = st.channels[chan];
    bool inserted = false;
    bool multiFile = false;
    prepareChannelLocked(st, backend, chan, inserted, multiFile, detach);
    if (!inserted) {
        forceUnmountLocked(ch);
        clearLegacyOpenFilesLocked(st, chan);
        return CARD_RESULT_NOCARD;
    }

    if (!multiFile) {
        BackendHooks::ensureStorage(backend, chan);
        ch.mounted = true;
        ch.detachCallback = detachCallback;
        return CARD_RESULT_READY;
    }

    const fs::path dirPath = pathFromUtf8(ch.slotDir);
    std::error_code ec;
    fs::create_directories(dirPath, ec);
    if (ec || !fs::is_directory(dirPath, ec) || ec) {
        forceUnmountLocked(ch);
        return CARD_RESULT_IOERROR;
    }

    if (!ch.mounted)
        clearChannelSlotsLocked(ch);

    if (!anySlotOpenLocked(ch)) {
        if (!recoverTmpFilesLocked(backend, chan, dirPath) ||
            !scanSlotFilesLocked(backend, ch, chan, dirPath) ||
            ch.hasConflict) {
            forceUnmountLocked(ch);
            return CARD_RESULT_IOERROR;
        }
    }

    ch.mounted = true;
    ch.detachCallback = detachCallback;
    return CARD_RESULT_READY;
}

s32 unmountChannelLocked(CardState& st, MemcardBackend& backend, s32 chan, std::vector<File>& flushed) {
    auto& ch = st.channels[chan];
    const bool inserted = BackendHooks::isCardInserted(backend, chan, ch.mounted);
    if (!ch.mounted) {
        ch.slotDir = BackendHooks::resolveSlotDir(backend, chan);
        ch.multiFile = !ch.slotDir.empty();
    }
    ch.detachCallback = nullptr;

    s32 result = CARD_RESULT_READY;
    if (ch.multiFile) {
        if (ch.mounted) {
            if (inserted) {
                for (auto& slot : ch.slots) {
                    if (slot.used && slot.isOpen())
                        flushDirtyFileLocked(backend, slot.openFile, flushed, result);
                }
            }
            forceUnmountLocked(ch);
        }
    } else {
        for (size_t i = 0; i < MAX_OPEN_FILES; ++i) {
            if (s_openFiles[i].used && s_openFiles[i].file.channel == chan) {
                if (inserted)
                    flushDirtyFileLocked(backend, s_openFiles[i].file, flushed, result);
                s_openFiles[i].used = false;
                s_openFiles[i].file = {};
                st.legacyOpenCount[i] = 0;
            }
        }
        ch.mounted = false;
    }
    return recordResultLocked(st, chan, result);
}

s32 formatChannelLocked(CardState& st, MemcardBackend& backend, s32 chan, PendingDetach& detach) {
    auto& ch = st.channels[chan];
    bool inserted = false;
    bool multiFile = false;
    if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach))
        return CARD_RESULT_NOCARD;
    if (!multiFile)
        return CARD_RESULT_READY;

    const fs::path dir = pathFromUtf8(ch.slotDir);
    std::vector<fs::path> entries;
    if (!collectDirectoryFiles(dir, entries)) {
        forceUnmountLocked(ch);
        return CARD_RESULT_IOERROR;
    }
    bool anyError = false;
    for (const auto& entryPath : entries) {
        const std::string fn = pathToUtf8(entryPath.filename());
        const bool isGci = (fn.size() > 4 && endsWithIgnoreCase(fn, ".gci")) ||
                           (fn.size() > 8 && endsWithIgnoreCase(fn, ".gci.tmp"));
        if (isGci) {
            std::error_code rmEc;
            fs::remove(entryPath, rmEc);
            if (rmEc)
                anyError = true;
        }
    }
    clearChannelSlotsLocked(ch);
    if (anyError) {
        if (!scanSlotFilesLocked(backend, ch, chan, dir) || ch.hasConflict)
            forceUnmountLocked(ch);
        return CARD_RESULT_IOERROR;
    }
    return CARD_RESULT_READY;
}

s32 createMultiFileSlotLocked(ChannelState& ch, MemcardBackend& backend, s32 chan,
                              std::string_view nameView, size_t size, bool keepOpen,
                              s32& outSlot, File* outDirectFile, std::optional<File>& flushed) {
    if (size == 0 || size > kMaxCardFileSize)
        return CARD_RESULT_FATAL_ERROR;
    if (findSlotByNameLocked(ch, nameView) >= 0)
        return CARD_RESULT_EXIST;
    const s32 freeSlot = findFreeSlotLocked(ch);
    if (freeSlot < 0)
        return CARD_RESULT_NOENT;
    const CardProfile profile = BackendHooks::cardProfile(backend, chan);
    const FreeSpace space = computeFreeSpaceLocked(ch, profile.sizeMbits, true);
    if (bytesToBlocks(size) > space.freeBlocks)
        return CARD_RESULT_INSSPACE;

    const std::string gciPath = makeUniqueSlotGciPathLocked(ch, nameView);
    if (gciPath.empty())
        return CARD_RESULT_IOERROR;

    File created;
    const Result r = createGciFile(backend, chan, nameView, gciPath, size, created);
    if (r != Result::Ok)
        return translateResult(r);

    DirEntry& entry = ch.slots[freeSlot];
    entry = DirEntry{};
    entry.used = true;
    entry.cardName = std::string(nameView);
    entry.gciPath = gciPath;
    syncDirFromFile(entry.dir, created);
    if (keepOpen) {
        entry.openCount = 1;
        entry.openFile = std::move(created);
        flushed = entry.openFile;
    } else {
        flushed = created;
        if (outDirectFile)
            *outDirectFile = std::move(created);
    }
    outSlot = freeSlot;
    return CARD_RESULT_READY;
}

s32 openDirSlotLocked(ChannelState& ch, MemcardBackend& backend, s32 chan, s32 fileNo, CARDFileInfo* fileInfo) {
    DirEntry& entry = ch.slots[fileNo];
    if (entry.truncated)
        return CARD_RESULT_BROKEN;

    if (entry.openCount == 0) {
        const std::string path =
            entry.gciPath.empty() ? makeUniqueSlotGciPathLocked(ch, entry.cardName) : entry.gciPath;
        if (path.empty())
            return CARD_RESULT_IOERROR;
        const Result r = readGciFile(backend, chan, entry.cardName, path, entry.openFile, false);
        if (r != Result::Ok)
            return translateResult(r);
    }
    ++entry.openCount;
    fileInfo->chan = chan;
    fileInfo->fileNo = fileNo;
    fileInfo->offset = 0;
    fileInfo->length = static_cast<s32>(entry.openFile.size);
    fileInfo->iBlock = entry.dir.startBlock;
    return CARD_RESULT_READY;
}

s32 commitFileMoveLocked(MemcardBackend& backend, File& file, const std::string& oldPath,
                         const std::string& newPath, bool skipSwap) {
    const bool sameFile = filesEquivalent(oldPath, newPath);
    const Result writeRes = writeGciFile(backend, file, skipSwap);
    if (writeRes != Result::Ok)
        return translateResult(writeRes);
    if (!sameFile && !removeFile(oldPath)) {
        removeFile(newPath);
        return CARD_RESULT_IOERROR;
    }
    return CARD_RESULT_READY;
}

s32 renameRawGciLocked(MemcardBackend& backend, s32 chan, std::string_view oldName,
                       std::string_view newName, const std::string& oldPath,
                       const std::string& newPath, u32& outTime, std::optional<File>& flushed) {
    File raw;
    const Result openRes = readGciFile(backend, chan, oldName, oldPath, raw, true);
    if (openRes != Result::Ok)
        return translateResult(openRes);
    raw.cardName = std::string(newName);
    raw.gciPath = newPath;
    raw.time = BackendHooks::currentTimeSeconds(backend);
    const s32 moveRes = commitFileMoveLocked(backend, raw, oldPath, newPath, true);
    if (moveRes != CARD_RESULT_READY)
        return moveRes;
    outTime = raw.time;
    flushed = std::move(raw);
    return CARD_RESULT_READY;
}

s32 updateSlotDirLocked(MemcardBackend& backend, s32 chan, SlotTarget& target,
                        const CARDDir& nextDir, std::optional<File>& outFlushed) {
    if (target.file) {
        syncFileFromDir(*target.file, nextDir);
        target.file->dirty = true;
        if (target.entry)
            target.entry->dir = nextDir;
        return CARD_RESULT_READY;
    }

    DirEntry& entry = *target.entry;
    if (entry.truncated)
        return CARD_RESULT_BROKEN;

    const u32 previousOffsetData = computeLayout(entry.dir).offsetData;

    File raw;
    const Result openRes = readGciFile(backend, chan, entry.cardName, entry.gciPath, raw, true);
    if (openRes != Result::Ok)
        return translateResult(openRes);

    syncFileFromDir(raw, nextDir);
    if (!raw.data.empty())
        BackendHooks::onClosedStatusUpdate(backend, raw, previousOffsetData, raw.data.data(), raw.data.size());
    raw.dirty = true;
    const Result flushRes = writeGciFile(backend, raw, true);
    if (flushRes != Result::Ok)
        return translateResult(flushRes);

    entry.dir = nextDir;
    outFlushed = std::move(raw);
    return CARD_RESULT_READY;
}

s32 removeFileByNameLocked(CardState& st, MemcardBackend& backend, s32 chan, std::string_view nameView,
                           PendingDetach& detach, bool* outUnsupported = nullptr, bool* outNotMounted = nullptr) {
    if (outUnsupported)
        *outUnsupported = false;
    if (outNotMounted)
        *outNotMounted = false;
    auto& ch = st.channels[chan];
    bool inserted = false;
    bool multiFile = false;
    if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach)) {
        if (outNotMounted)
            *outNotMounted = inserted && multiFile;
        return CARD_RESULT_NOCARD;
    }
    if (!multiFile) {
        const std::string path = BackendHooks::resolveGciPath(backend, chan, nameView);
        if (path.empty()) {
            if (outUnsupported)
                *outUnsupported = true;
            return CARD_RESULT_FATAL_ERROR;
        }
        return removeFile(path) ? CARD_RESULT_READY : CARD_RESULT_NOFILE;
    }
    const s32 fileNo = findSlotByNameLocked(ch, nameView);
    return fileNo < 0 ? CARD_RESULT_NOFILE : deleteDirSlotLocked(ch.slots[fileNo]);
}

Result resultFromCardCode(s32 code) {
    switch (code) {
    case CARD_RESULT_READY:
        return Result::Ok;
    case CARD_RESULT_NOCARD:
        return Result::NoCard;
    case CARD_RESULT_NOFILE:
        return Result::NoFile;
    case CARD_RESULT_EXIST:
        return Result::FileExists;
    case CARD_RESULT_INSSPACE:
    case CARD_RESULT_NOENT:
        return Result::NoFreeSpace;
    case CARD_RESULT_BROKEN:
        return Result::CorruptData;
    case CARD_RESULT_IOERROR:
        return Result::IoError;
    default:
        return Result::FatalError;
    }
}

template <typename Fn>
s32 withChannel(s32 chan, Fn&& fn) {
    if (!isValidChannel(chan))
        return CARD_RESULT_FATAL_ERROR;

    PendingDetach detach;
    std::optional<File> flushed;
    MemcardBackend* backendPtr = nullptr;
    s32 result = CARD_RESULT_READY;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        MemcardBackend& backend = GetBackend();
        backendPtr = &backend;
        result = recordResultLocked(st, chan, fn(st, backend, detach, flushed));
    }
    detach.fire();
    notifyFlushed(backendPtr, flushed);
    return result;
}

} // namespace

OpenFile s_openFiles[MAX_OPEN_FILES] = {};

void SetBackend(MemcardBackend* backend) {
    auto& st = cardState();
    std::lock_guard<std::mutex> lock(st.mutex);
    resetAllStateLocked(st);
    st.activeBackend.store(backend ? backend : &st.nullBackend, std::memory_order_release);
}

MemcardBackend& GetBackend() {
    return *cardState().activeBackend.load(std::memory_order_acquire);
}

std::string MemcardBackend::resolveGciPath(int, std::string_view) {
    return {};
}

bool MemcardBackend::isRecognizedHeader(const u8 header[kGciHeaderSize]) {
    return header != nullptr && header[0] != 0 && header[0x08] != 0;
}

void MemcardBackend::swapToNative(u8*, size_t) {}

void MemcardBackend::swapToDisk(u8*, size_t) {}

void MemcardBackend::writeHeader(u8 header[kGciHeaderSize], const File& file) {
    encodeHeaderFromFile(header, file);
}

u32 MemcardBackend::currentTimeSeconds() const {
    const OSTime ticks = OSGetTime();
    return ticks > 0 ? static_cast<u32>(OSTicksToSeconds(ticks)) : 0u;
}

u32 MemcardBackend::CalcChecksum16(const u8* data, size_t size) {
    u16 high = 0, low = 0;
    const u16* d = reinterpret_cast<const u16*>(data);
    for (size_t i = 0; i < size / 2; ++i) {
        high += d[i];
        low += static_cast<u16>(~d[i]);
    }
    return (static_cast<u32>(high) << 16) | low;
}

u64 MemcardBackend::CalcChecksumGameData(const u8* data, size_t size) {
    u32 high = 0, low = 0;
    for (size_t i = 0; i < size; ++i) {
        high += data[i];
        low += ~static_cast<u32>(data[i]);
    }
    return (static_cast<u64>(high) << 32) | low;
}

Result MemcardBackend::mount(int channel) {
    if (!isValidChannel(channel))
        return Result::InvalidChannel;
    PendingDetach detach;
    s32 code = CARD_RESULT_READY;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        code = recordResultLocked(st, channel, mountChannelLocked(st, *this, channel, nullptr, detach));
    }
    detach.fire();
    return resultFromCardCode(code);
}

Result MemcardBackend::unmount(int channel) {
    if (!isValidChannel(channel))
        return Result::InvalidChannel;
    std::vector<File> flushed;
    s32 code = CARD_RESULT_READY;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        code = unmountChannelLocked(st, *this, channel, flushed);
    }
    notifyFlushedList(this, flushed);
    return resultFromCardCode(code);
}

Result MemcardBackend::probe(int channel, CardInfo& info) {
    if (!isValidChannel(channel))
        return Result::InvalidChannel;
    PendingDetach detach;
    Result res = Result::Ok;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        bool inserted = false;
        bool multiFile = false;
        prepareChannelLocked(st, *this, channel, inserted, multiFile, detach);
        if (!inserted) {
            res = Result::NoCard;
        } else {
            const CardProfile profile = cardProfile(channel);
            const auto& ch = st.channels[channel];
            const FreeSpace space = computeFreeSpaceLocked(ch, profile.sizeMbits, ch.mounted && ch.multiFile);
            info.capacityBytes = static_cast<size_t>(profile.sizeMbits) * 131072u;
            info.sectorSizeBytes = kSectorSize;
            info.freeBytes = static_cast<size_t>(space.freeBlocks) * kSectorSize;
            info.freeFiles = space.freeFiles;
            info.serialNumber = profile.serialNo;
        }
    }
    detach.fire();
    return res;
}

Result MemcardBackend::format(int channel) {
    if (!isValidChannel(channel))
        return Result::InvalidChannel;
    PendingDetach detach;
    s32 code = CARD_RESULT_READY;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        code = recordResultLocked(st, channel, formatChannelLocked(st, *this, channel, detach));
    }
    detach.fire();
    return resultFromCardCode(code);
}

Result MemcardBackend::open(int channel, std::string_view name, File& file) {
    if (!isValidChannel(channel))
        return Result::InvalidChannel;
    if (name.empty())
        return Result::InvalidArgument;
    PendingDetach detach;
    Result res = Result::Ok;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        bool inserted = false;
        bool multiFile = false;
        prepareChannelLocked(st, *this, channel, inserted, multiFile, detach);
        if (!inserted) {
            res = Result::NoCard;
        } else if (multiFile) {
            const auto& ch = st.channels[channel];
            if (!ch.mounted) {
                res = Result::NotMounted;
            } else {
                const s32 idx = findSlotByNameLocked(ch, name);
                if (idx < 0)
                    res = Result::NoFile;
                else if (ch.slots[idx].truncated)
                    res = Result::CorruptData;
                else
                    res = readGciFile(*this, channel, name, ch.slots[idx].gciPath, file, false);
            }
        } else {
            res = readGciFile(*this, channel, name, resolveGciPath(channel, name), file, false);
        }
    }
    detach.fire();
    return res;
}

Result MemcardBackend::create(int channel, std::string_view name, size_t size, File& file) {
    if (!isValidChannel(channel))
        return Result::InvalidChannel;
    if (name.empty() || size == 0)
        return Result::InvalidArgument;
    PendingDetach detach;
    std::optional<File> flushed;
    Result res = Result::Ok;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        bool inserted = false;
        bool multiFile = false;
        prepareChannelLocked(st, *this, channel, inserted, multiFile, detach);
        if (!inserted) {
            res = Result::NoCard;
        } else if (multiFile) {
            auto& ch = st.channels[channel];
            const std::string nameStr(name);
            std::string_view validName;
            if (!ch.mounted) {
                res = Result::NotMounted;
            } else if (name.find('\0') != std::string_view::npos ||
                       validateCardFileName(nameStr.c_str(), validName) != CARD_RESULT_READY) {
                res = Result::InvalidArgument;
            } else if (size > kMaxCardFileSize || (size % kSectorSize) != 0) {
                res = Result::InvalidSize;
            } else {
                s32 slotIdx = -1;
                const s32 code = createMultiFileSlotLocked(ch, *this, channel, validName, size, false, slotIdx, &file, flushed);
                res = resultFromCardCode(code);
            }
        } else {
            res = createGciFile(*this, channel, name, resolveGciPath(channel, name), size, file);
            if (res == Result::Ok)
                flushed = file;
        }
    }
    detach.fire();
    notifyFlushed(this, flushed);
    return res;
}

Result MemcardBackend::flush(File& file) {
    std::optional<File> flushed;
    Result res = Result::Ok;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        res = writeGciFile(*this, file, false);
        if (res == Result::Ok)
            flushed = file;
    }
    notifyFlushed(this, flushed);
    return res;
}

Result MemcardBackend::close(File& file) {
    std::optional<File> flushed;
    Result res = Result::Ok;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        if (!file.IsOpen()) {
            res = Result::InvalidFile;
        } else if (file.dirty) {
            res = writeGciFile(*this, file, false);
            if (res == Result::Ok)
                flushed = file;
        }
    }
    notifyFlushed(this, flushed);
    return res;
}

Result MemcardBackend::read(File& file, void* dst, size_t size, size_t offset) {
    auto& st = cardState();
    std::lock_guard<std::mutex> lock(st.mutex);
    return readFileData(file, dst, size, offset);
}

Result MemcardBackend::write(File& file, const void* src, size_t size, size_t offset) {
    std::optional<File> flushed;
    Result res = Result::Ok;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        bool didFlush = false;
        res = writeFileData(*this, file, src, size, offset, didFlush);
        if (res == Result::Ok && didFlush)
            flushed = file;
    }
    notifyFlushed(this, flushed);
    return res;
}

Result MemcardBackend::remove(int channel, std::string_view name) {
    if (!isValidChannel(channel))
        return Result::InvalidChannel;
    if (name.empty())
        return Result::InvalidArgument;
    PendingDetach detach;
    Result res = Result::Ok;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        bool unsupported = false;
        bool notMounted = false;
        const s32 code = removeFileByNameLocked(st, *this, channel, name, detach, &unsupported, &notMounted);
        if (unsupported)
            res = Result::Unsupported;
        else if (notMounted)
            res = Result::NotMounted;
        else
            res = resultFromCardCode(code);
    }
    detach.fire();
    return res;
}

namespace internal {

void init() {
    auto& st = cardState();
    std::lock_guard<std::mutex> lock(st.mutex);
    resetAllStateLocked(st);
}

s32 mount(s32 chan, CARDCallback detachCallback) {
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        return mountChannelLocked(st, backend, chan, detachCallback, detach);
    });
}

s32 unmount(s32 chan) {
    if (!isValidChannel(chan))
        return CARD_RESULT_FATAL_ERROR;

    std::vector<File> flushed;
    MemcardBackend* backendPtr = nullptr;
    s32 result = CARD_RESULT_READY;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        MemcardBackend& backend = GetBackend();
        backendPtr = &backend;
        result = unmountChannelLocked(st, backend, chan, flushed);
    }
    notifyFlushedList(backendPtr, flushed);
    return result;
}

s32 probeEx(s32 chan, s32* memSize, s32* sectorSize) {
    if (!isValidChannel(chan))
        return CARD_RESULT_FATAL_ERROR;

    PendingDetach detach;
    s32 result = CARD_RESULT_READY;
    {
        auto& st = cardState();
        std::lock_guard<std::mutex> lock(st.mutex);
        MemcardBackend& backend = GetBackend();
        bool inserted = false;
        bool multiFile = false;
        prepareChannelLocked(st, backend, chan, inserted, multiFile, detach);
        if (!inserted) {
            result = CARD_RESULT_NOCARD;
        } else {
            if (memSize)
                *memSize = static_cast<s32>(BackendHooks::cardProfile(backend, chan).sizeMbits);
            if (sectorSize)
                *sectorSize = static_cast<s32>(kSectorSize);
        }
    }
    detach.fire();
    return result;
}

s32 checkEx(s32 chan, s32* xferBytes) {
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        auto& ch = st.channels[chan];
        bool inserted = false;
        bool multiFile = false;
        if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach))
            return CARD_RESULT_NOCARD;
        if (multiFile && !anySlotOpenLocked(ch) &&
            (!scanSlotFilesLocked(backend, ch, chan, pathFromUtf8(ch.slotDir)) || ch.hasConflict)) {
            forceUnmountLocked(ch);
            return CARD_RESULT_IOERROR;
        }
        if (xferBytes)
            *xferBytes = 0;
        ch.xferredBytes = 0;
        return CARD_RESULT_READY;
    });
}

s32 format(s32 chan) {
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        return formatChannelLocked(st, backend, chan, detach);
    });
}

s32 freeBlocks(s32 chan, s32* byteNotUsed, s32* filesNotUsed) {
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        auto& ch = st.channels[chan];
        bool inserted = false;
        bool multiFile = false;
        if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach))
            return CARD_RESULT_NOCARD;
        const CardProfile profile = BackendHooks::cardProfile(backend, chan);
        const FreeSpace space = computeFreeSpaceLocked(ch, profile.sizeMbits, multiFile);
        if (byteNotUsed) {
            const uint64_t bytes = static_cast<uint64_t>(space.freeBlocks) * kSectorSize;
            const uint64_t maxS32 = static_cast<uint64_t>((std::numeric_limits<s32>::max)());
            *byteNotUsed = static_cast<s32>(bytes > maxS32 ? maxS32 : bytes);
        }
        if (filesNotUsed)
            *filesNotUsed = static_cast<s32>(space.freeFiles);
        return CARD_RESULT_READY;
    });
}

s32 getSerialNo(s32 chan, u64* serialNo) {
    if (!serialNo)
        return CARD_RESULT_FATAL_ERROR;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        bool inserted = false;
        bool multiFile = false;
        if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach))
            return CARD_RESULT_NOCARD;
        *serialNo = BackendHooks::cardProfile(backend, chan).serialNo;
        return CARD_RESULT_READY;
    });
}

s32 getMemSize(s32 chan, u16* size) {
    if (!size)
        return CARD_RESULT_FATAL_ERROR;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        bool inserted = false;
        bool multiFile = false;
        if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach))
            return CARD_RESULT_NOCARD;
        *size = BackendHooks::cardProfile(backend, chan).sizeMbits;
        return CARD_RESULT_READY;
    });
}

s32 getSectorSize(s32 chan, u32* size) {
    if (!size)
        return CARD_RESULT_FATAL_ERROR;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        bool inserted = false;
        bool multiFile = false;
        if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach))
            return CARD_RESULT_NOCARD;
        *size = kSectorSize;
        return CARD_RESULT_READY;
    });
}

s32 open(s32 chan, const char* fileName, CARDFileInfo* fileInfo) {
    if (!fileInfo)
        return CARD_RESULT_FATAL_ERROR;
    fileInfo->chan = -1;
    std::string_view nameView;
    const s32 nameErr = validateCardFileName(fileName, nameView);
    if (nameErr != CARD_RESULT_READY)
        return nameErr;

    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        auto& ch = st.channels[chan];
        bool inserted = false;
        bool multiFile = false;
        if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach))
            return CARD_RESULT_NOCARD;
        if (multiFile) {
            const s32 fileNo = findSlotByNameLocked(ch, nameView);
            return fileNo < 0 ? CARD_RESULT_NOFILE : openDirSlotLocked(ch, backend, chan, fileNo, fileInfo);
        }

        const int fileNo = AllocateFileSlot();
        if (fileNo < 0)
            return CARD_RESULT_FATAL_ERROR;
        File* file = GetFile(fileNo);
        const Result r = readGciFile(
            backend, chan, nameView, BackendHooks::resolveGciPath(backend, chan, nameView), *file, false);
        if (r != Result::Ok) {
            FreeFileSlot(fileNo);
            return translateResult(r);
        }
        st.legacyOpenCount[fileNo] = 1;
        fileInfo->chan = chan;
        fileInfo->fileNo = fileNo;
        fileInfo->offset = 0;
        fileInfo->length = static_cast<s32>(file->size);
        fileInfo->iBlock = file->startBlock;
        return CARD_RESULT_READY;
    });
}

s32 fastOpen(s32 chan, s32 fileNo, CARDFileInfo* fileInfo) {
    if (!fileInfo)
        return CARD_RESULT_FATAL_ERROR;
    fileInfo->chan = -1;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        SlotTarget target;
        const s32 err = resolveSlotTargetLocked(st, backend, chan, fileNo, false, target, detach);
        if (err != CARD_RESULT_READY)
            return err;
        if (target.multiFile)
            return openDirSlotLocked(st.channels[chan], backend, chan, fileNo, fileInfo);
        if (st.legacyOpenCount[target.legacyFileNo] <= 0)
            st.legacyOpenCount[target.legacyFileNo] = 1;
        ++st.legacyOpenCount[target.legacyFileNo];
        fileInfo->chan = chan;
        fileInfo->fileNo = fileNo;
        fileInfo->offset = 0;
        fileInfo->length = static_cast<s32>(target.file->size);
        fileInfo->iBlock = target.file->startBlock;
        return CARD_RESULT_READY;
    });
}

s32 close(CARDFileInfo* fileInfo) {
    if (!fileInfo)
        return CARD_RESULT_FATAL_ERROR;
    const s32 chan = fileInfo->chan;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>& flushed) -> s32 {
        SlotTarget target;
        const s32 err = resolveSlotTargetLocked(st, backend, chan, fileInfo->fileNo, true, target, detach);
        if (err != CARD_RESULT_READY)
            return err;

        s32 res = CARD_RESULT_READY;
        bool didFlush = false;
        File& file = *target.file;
        if (file.dirty) {
            const u32 prevTime = file.time;
            if (file.time == 0)
                file.time = BackendHooks::currentTimeSeconds(backend);
            const Result r = writeGciFile(backend, file, false);
            if (r != Result::Ok) {
                file.time = prevTime;
                res = translateResult(r);
            } else {
                if (target.entry)
                    target.entry->dir.time = file.time;
                didFlush = true;
            }
        }

        if (target.entry) {
            if (target.entry->openCount > 1) {
                if (didFlush)
                    flushed = file;
                --target.entry->openCount;
            } else {
                if (didFlush)
                    flushed = std::move(target.entry->openFile);
                target.entry->openCount = 0;
                target.entry->openFile = {};
                if (res != CARD_RESULT_READY)
                    reloadSlotDirHeaderFromDisk(*target.entry);
            }
        } else {
            if (st.legacyOpenCount[target.legacyFileNo] > 1) {
                if (didFlush)
                    flushed = file;
                --st.legacyOpenCount[target.legacyFileNo];
            } else {
                if (didFlush)
                    flushed = std::move(file);
                st.legacyOpenCount[target.legacyFileNo] = 0;
                FreeFileSlot(target.legacyFileNo);
            }
        }

        fileInfo->chan = -1;
        return res;
    });
}

s32 create(s32 chan, const char* fileName, u32 size, CARDFileInfo* fileInfo) {
    if (!fileInfo)
        return CARD_RESULT_FATAL_ERROR;
    fileInfo->chan = -1;
    std::string_view nameView;
    const s32 nameErr = validateCardFileName(fileName, nameView);
    if (nameErr != CARD_RESULT_READY)
        return nameErr;
    if (size == 0 || (size % kSectorSize) != 0 || size > kMaxCardFileSize)
        return CARD_RESULT_FATAL_ERROR;

    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>& flushed) -> s32 {
        auto& ch = st.channels[chan];
        bool inserted = false;
        bool multiFile = false;
        if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach))
            return CARD_RESULT_NOCARD;

        if (multiFile) {
            s32 freeSlot = -1;
            const s32 res = createMultiFileSlotLocked(ch, backend, chan, nameView, size, true, freeSlot, nullptr, flushed);
            if (res != CARD_RESULT_READY)
                return res;
            const DirEntry& entry = ch.slots[freeSlot];
            fileInfo->chan = chan;
            fileInfo->fileNo = freeSlot;
            fileInfo->offset = 0;
            fileInfo->length = static_cast<s32>(entry.openFile.size);
            fileInfo->iBlock = entry.dir.startBlock;
            return CARD_RESULT_READY;
        }

        const int fileNo = AllocateFileSlot();
        if (fileNo < 0)
            return CARD_RESULT_FATAL_ERROR;
        File* file = GetFile(fileNo);
        const Result r = createGciFile(
            backend, chan, nameView, BackendHooks::resolveGciPath(backend, chan, nameView), size, *file);
        if (r != Result::Ok) {
            FreeFileSlot(fileNo);
            return translateResult(r);
        }
        st.legacyOpenCount[fileNo] = 1;
        flushed = *file;
        fileInfo->chan = chan;
        fileInfo->fileNo = fileNo;
        fileInfo->offset = 0;
        fileInfo->length = static_cast<s32>(file->size);
        fileInfo->iBlock = file->startBlock;
        return CARD_RESULT_READY;
    });
}

s32 remove(s32 chan, const char* fileName) {
    std::string_view nameView;
    const s32 nameErr = validateCardFileName(fileName, nameView);
    if (nameErr != CARD_RESULT_READY)
        return nameErr;

    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        return removeFileByNameLocked(st, backend, chan, nameView, detach);
    });
}

s32 fastDelete(s32 chan, s32 fileNo) {
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        SlotTarget target;
        const s32 err = resolveSlotTargetLocked(st, backend, chan, fileNo, false, target, detach);
        if (err != CARD_RESULT_READY)
            return err;
        if (target.multiFile)
            return deleteDirSlotLocked(*target.entry);
        const std::string path = target.file->gciPath;
        if (path.empty())
            return CARD_RESULT_FATAL_ERROR;
        if (!removeFile(path))
            return CARD_RESULT_NOFILE;
        st.legacyOpenCount[target.legacyFileNo] = 0;
        FreeFileSlot(target.legacyFileNo);
        return CARD_RESULT_READY;
    });
}

s32 read(CARDFileInfo* fileInfo, void* buf, s32 length, s32 offset) {
    if (!fileInfo || !buf || length < 0 || offset < 0)
        return CARD_RESULT_FATAL_ERROR;
    const s32 chan = fileInfo->chan;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        SlotTarget target;
        const s32 err = resolveSlotTargetLocked(st, backend, chan, fileInfo->fileNo, true, target, detach);
        if (err != CARD_RESULT_READY)
            return err;
        const size_t len = static_cast<size_t>(length);
        const size_t ofs = static_cast<size_t>(offset);
        const Result r = readFileData(*target.file, buf, len, ofs);
        if (r == Result::Ok) {
            fileInfo->offset = static_cast<s32>(ofs + len);
            st.channels[chan].xferredBytes = length;
        }
        return translateResult(r);
    });
}

s32 write(CARDFileInfo* fileInfo, const void* buf, s32 length, s32 offset) {
    if (!fileInfo || !buf || length < 0 || offset < 0)
        return CARD_RESULT_FATAL_ERROR;
    const s32 chan = fileInfo->chan;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>& flushed) -> s32 {
        SlotTarget target;
        const s32 err = resolveSlotTargetLocked(st, backend, chan, fileInfo->fileNo, true, target, detach);
        if (err != CARD_RESULT_READY)
            return err;
        const size_t len = static_cast<size_t>(length);
        const size_t ofs = static_cast<size_t>(offset);
        bool didFlush = false;
        const Result r = writeFileData(backend, *target.file, buf, len, ofs, didFlush);
        if (r != Result::Ok)
            return translateResult(r);
        if (target.entry)
            target.entry->dir.time = target.file->time;
        if (didFlush)
            flushed = *target.file;
        fileInfo->offset = static_cast<s32>(ofs + len);
        st.channels[chan].xferredBytes = length;
        return CARD_RESULT_READY;
    });
}

s32 rename(s32 chan, const char* oldName, const char* newName) {
    std::string_view oldView;
    std::string_view newView;
    const s32 oldErr = validateCardFileName(oldName, oldView);
    if (oldErr != CARD_RESULT_READY)
        return oldErr;
    const s32 newErr = validateCardFileName(newName, newView);
    if (newErr != CARD_RESULT_READY)
        return newErr;

    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>& flushed) -> s32 {
        auto& ch = st.channels[chan];
        bool inserted = false;
        bool multiFile = false;
        if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach))
            return CARD_RESULT_NOCARD;

        if (!multiFile) {
            const std::string oldPath = BackendHooks::resolveGciPath(backend, chan, oldView);
            const std::string newPath = BackendHooks::resolveGciPath(backend, chan, newView);
            if (oldPath.empty() || newPath.empty())
                return CARD_RESULT_NOFILE;
            if (FILE* exists = openFile(oldPath, "rb")) {
                std::fclose(exists);
            } else {
                return CARD_RESULT_NOFILE;
            }
            if (oldView == newView)
                return CARD_RESULT_EXIST;
            std::error_code exEc;
            if (!filesEquivalent(oldPath, newPath) && fs::exists(pathFromUtf8(newPath), exEc) && !exEc)
                return CARD_RESULT_EXIST;

            u32 newTime = 0;
            const s32 res = renameRawGciLocked(backend, chan, oldView, newView, oldPath, newPath, newTime, flushed);
            if (res != CARD_RESULT_READY)
                return res;
            for (size_t i = 0; i < MAX_OPEN_FILES; ++i) {
                if (s_openFiles[i].used && s_openFiles[i].file.channel == chan &&
                    (s_openFiles[i].file.cardName == oldView || filesEquivalent(s_openFiles[i].file.gciPath, oldPath))) {
                    s_openFiles[i].file.cardName = std::string(newView);
                    s_openFiles[i].file.gciPath = newPath;
                    s_openFiles[i].file.time = newTime;
                }
            }
            return CARD_RESULT_READY;
        }

        const s32 srcIdx = findSlotByNameLocked(ch, oldView);
        if (srcIdx < 0)
            return CARD_RESULT_NOFILE;
        if (findSlotByNameLocked(ch, newView) >= 0)
            return CARD_RESULT_EXIST;

        DirEntry& entry = ch.slots[srcIdx];
        if (entry.truncated)
            return CARD_RESULT_BROKEN;

        const std::string oldPath = entry.gciPath;
        const std::string newPath = makeUniqueSlotGciPathLocked(ch, newView, srcIdx, oldPath);
        if (newPath.empty())
            return CARD_RESULT_IOERROR;

        if (entry.isOpen() && entry.openFile.dirty) {
            const std::string prevName = entry.openFile.cardName;
            const std::string prevPath = entry.openFile.gciPath;
            const u32 prevTime = entry.openFile.time;
            const bool prevDirty = entry.openFile.dirty;
            entry.openFile.cardName = std::string(newView);
            entry.openFile.gciPath = newPath;
            entry.openFile.time = BackendHooks::currentTimeSeconds(backend);
            const s32 moveRes = commitFileMoveLocked(backend, entry.openFile, oldPath, newPath, false);
            if (moveRes != CARD_RESULT_READY) {
                entry.openFile.cardName = prevName;
                entry.openFile.gciPath = prevPath;
                entry.openFile.time = prevTime;
                entry.openFile.dirty = prevDirty;
                return moveRes;
            }
            entry.cardName = std::string(newView);
            entry.gciPath = newPath;
            syncDirFromFile(entry.dir, entry.openFile);
            flushed = entry.openFile;
            return CARD_RESULT_READY;
        }

        u32 newTime = 0;
        const s32 res = renameRawGciLocked(backend, chan, oldView, newView, oldPath, newPath, newTime, flushed);
        if (res != CARD_RESULT_READY)
            return res;

        entry.cardName = std::string(newView);
        entry.gciPath = newPath;
        std::memset(entry.dir.fileName, 0, CARD_FILENAME_MAX);
        std::memcpy(entry.dir.fileName, newView.data(), newView.size());
        entry.dir.time = newTime;
        if (entry.isOpen()) {
            entry.openFile.cardName = std::string(newView);
            entry.openFile.gciPath = newPath;
            entry.openFile.time = newTime;
        }
        return CARD_RESULT_READY;
    });
}

s32 getStatus(s32 chan, s32 fileNo, CARDStat* stat) {
    if (!stat)
        return CARD_RESULT_FATAL_ERROR;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        SlotTarget target;
        const s32 err = resolveSlotTargetLocked(st, backend, chan, fileNo, false, target, detach);
        if (err != CARD_RESULT_READY)
            return err;
        if (!target.file && target.entry->truncated)
            return CARD_RESULT_BROKEN;
        CARDDir dir = {};
        u32 byteLen = 0;
        if (target.file) {
            syncDirFromFile(dir, *target.file);
            byteLen = static_cast<u32>(target.file->size);
        } else {
            dir = target.entry->dir;
            byteLen = static_cast<u32>(dir.length) * kSectorSize;
        }
        populateStatFromDir(dir, byteLen, stat);
        return CARD_RESULT_READY;
    });
}

s32 getStatusEx(s32 chan, s32 fileNo, CARDDir* dir) {
    if (!dir)
        return CARD_RESULT_FATAL_ERROR;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        SlotTarget target;
        const s32 err = resolveSlotTargetLocked(st, backend, chan, fileNo, false, target, detach);
        if (err != CARD_RESULT_READY)
            return err;
        if (!target.file && target.entry->truncated)
            return CARD_RESULT_BROKEN;
        if (target.file)
            syncDirFromFile(*dir, *target.file);
        else
            *dir = target.entry->dir;
        return CARD_RESULT_READY;
    });
}

s32 setStatus(s32 chan, s32 fileNo, CARDStat* stat) {
    if (!stat)
        return CARD_RESULT_FATAL_ERROR;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>& flushed) -> s32 {
        SlotTarget target;
        const s32 err = resolveSlotTargetLocked(st, backend, chan, fileNo, false, target, detach);
        if (err != CARD_RESULT_READY)
            return err;
        CARDDir nextDir = target.entry ? target.entry->dir : CARDDir{};
        if (target.file)
            syncDirFromFile(nextDir, *target.file);
        nextDir.bannerFormat = stat->bannerFormat;
        nextDir.iconAddr = stat->iconAddr;
        nextDir.iconFormat = stat->iconFormat;
        nextDir.iconSpeed = stat->iconSpeed;
        nextDir.commentAddr = stat->commentAddr;
        nextDir.time = stat->time ? stat->time : BackendHooks::currentTimeSeconds(backend);

        const s32 res = updateSlotDirLocked(backend, chan, target, nextDir, flushed);
        if (res == CARD_RESULT_READY) {
            const u32 byteLen = target.file ? static_cast<u32>(target.file->size)
                                            : static_cast<u32>(nextDir.length) * kSectorSize;
            populateStatFromDir(nextDir, byteLen, stat);
        }
        return res;
    });
}

s32 setStatusEx(s32 chan, s32 fileNo, const CARDDir* dir) {
    if (!dir)
        return CARD_RESULT_FATAL_ERROR;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>& flushed) -> s32 {
        SlotTarget target;
        const s32 err = resolveSlotTargetLocked(st, backend, chan, fileNo, false, target, detach);
        if (err != CARD_RESULT_READY)
            return err;
        CARDDir nextDir = target.entry ? target.entry->dir : CARDDir{};
        if (target.file)
            syncDirFromFile(nextDir, *target.file);
        std::memcpy(nextDir.gameName, dir->gameName, 4);
        std::memcpy(nextDir.company, dir->company, 2);
        nextDir.bannerFormat = dir->bannerFormat;
        nextDir.time = dir->time ? dir->time : BackendHooks::currentTimeSeconds(backend);
        nextDir.iconAddr = dir->iconAddr;
        nextDir.iconFormat = dir->iconFormat;
        nextDir.iconSpeed = dir->iconSpeed;
        nextDir.permission = dir->permission;
        nextDir.copyTimes = dir->copyTimes;
        nextDir.startBlock = dir->startBlock;
        nextDir.commentAddr = dir->commentAddr;
        return updateSlotDirLocked(backend, chan, target, nextDir, flushed);
    });
}

s32 getAttributes(s32 chan, s32 fileNo, u8* attr) {
    if (!attr)
        return CARD_RESULT_FATAL_ERROR;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        SlotTarget target;
        const s32 err = resolveSlotTargetLocked(st, backend, chan, fileNo, false, target, detach);
        if (err != CARD_RESULT_READY)
            return err;
        if (!target.file && target.entry->truncated)
            return CARD_RESULT_BROKEN;
        *attr = target.file ? target.file->permission : target.entry->dir.permission;
        return CARD_RESULT_READY;
    });
}

s32 setAttributes(s32 chan, s32 fileNo, u8 attr) {
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>& flushed) -> s32 {
        SlotTarget target;
        const s32 err = resolveSlotTargetLocked(st, backend, chan, fileNo, false, target, detach);
        if (err != CARD_RESULT_READY)
            return err;
        CARDDir nextDir = target.entry ? target.entry->dir : CARDDir{};
        if (target.file)
            syncDirFromFile(nextDir, *target.file);
        nextDir.permission = attr;
        nextDir.time = BackendHooks::currentTimeSeconds(backend);
        return updateSlotDirLocked(backend, chan, target, nextDir, flushed);
    });
}

s32 cancel(CARDFileInfo* fileInfo) {
    if (!fileInfo)
        return CARD_RESULT_FATAL_ERROR;
    return withChannel(fileInfo->chan, [&](CardState& st, MemcardBackend& backend,
                                           PendingDetach& detach, std::optional<File>&) -> s32 {
        bool inserted = false;
        bool multiFile = false;
        return prepareChannelLocked(st, backend, fileInfo->chan, inserted, multiFile, detach)
                   ? CARD_RESULT_READY
                   : CARD_RESULT_NOCARD;
    });
}

s32 getResultCode(s32 chan) {
    if (!isValidChannel(chan))
        return CARD_RESULT_FATAL_ERROR;
    auto& st = cardState();
    std::lock_guard<std::mutex> lock(st.mutex);
    return st.channels[chan].lastResult;
}

s32 getXferredBytes(s32 chan) {
    if (!isValidChannel(chan))
        return 0;
    auto& st = cardState();
    std::lock_guard<std::mutex> lock(st.mutex);
    return st.channels[chan].xferredBytes;
}

s32 getEncoding(s32 chan, u16* encode) {
    if (!encode)
        return CARD_RESULT_FATAL_ERROR;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        bool inserted = false;
        bool multiFile = false;
        if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach))
            return CARD_RESULT_NOCARD;
        *encode = BackendHooks::cardProfile(backend, chan).encoding;
        return CARD_RESULT_READY;
    });
}

s32 getCurrentMode(s32 chan, u32* mode) {
    if (!mode)
        return CARD_RESULT_FATAL_ERROR;
    return withChannel(chan, [&](CardState& st, MemcardBackend& backend,
                                 PendingDetach& detach, std::optional<File>&) -> s32 {
        bool inserted = false;
        bool multiFile = false;
        if (!prepareChannelLocked(st, backend, chan, inserted, multiFile, detach))
            return CARD_RESULT_NOCARD;
        *mode = st.fastMode.load(std::memory_order_acquire) ? CARD_MODE_FAST : CARD_MODE_NORMAL;
        return CARD_RESULT_READY;
    });
}

BOOL getFastMode() {
    return cardState().fastMode.load(std::memory_order_acquire) ? TRUE : FALSE;
}

BOOL setFastMode(BOOL enable) {
    const bool prev = cardState().fastMode.exchange(enable != FALSE, std::memory_order_acq_rel);
    return prev ? TRUE : FALSE;
}

} // namespace internal

} // namespace rainfall::card
