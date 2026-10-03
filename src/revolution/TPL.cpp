#include <stdint.h>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "rainfall/platform/macros.h"
#include "revolution/tpl.h"
#include "revolution/os.h"

#if UINTPTR_MAX > 0xFFFFFFFF

namespace {

struct UnpackedTPL {
    std::vector<TPLDescriptor> descriptors;
    std::vector<TPLHeader> headers;
    std::vector<TPLClutHeader> clutHeaders;
};

static std::mutex s_tplMutex;
static std::unordered_map<const void*, std::unique_ptr<UnpackedTPL>> s_tplCache;

} // namespace

void TPLBind(TPLPalettePtr ptr) {
    if (!ptr) {
        return;
    }

    const u8* base = reinterpret_cast<const u8*>(ptr);
    const u32 version = *reinterpret_cast<const u32*>(base + 0);

    bool swapBE = false;
    if (version != 2142000) {
        if (BSWAP32(version) == 2142000) {
            swapBE = true;
        } else {
            OSPanic(__FILE__, 0x19, "invalid version number for texture palette");
        }
    }

    std::lock_guard<std::mutex> lock(s_tplMutex);

    auto it = s_tplCache.find(ptr);
    if (it != s_tplCache.end() && ptr->descriptorArray == it->second->descriptors.data()) {
        return;
    }

    auto readU32 = [base, swapBE](size_t offset) -> u32 {
        u32 val = *reinterpret_cast<const u32*>(base + offset);
        return swapBE ? BSWAP32(val) : val;
    };
    auto readU16 = [base, swapBE](size_t offset) -> u16 {
        u16 val = *reinterpret_cast<const u16*>(base + offset);
        return swapBE ? BSWAP16(val) : val;
    };
    auto readF32 = [readU32](size_t offset) -> f32 {
        u32 val = readU32(offset);
        f32 result;
        std::memcpy(&result, &val, sizeof(result));
        return result;
    };

    const u32 numDescriptors = readU32(4);
    const u32 descriptorArrayOffset = readU32(8);

    auto unpacked = std::make_unique<UnpackedTPL>();
    unpacked->descriptors.resize(numDescriptors);
    unpacked->headers.resize(numDescriptors);
    unpacked->clutHeaders.resize(numDescriptors);

    for (u32 i = 0; i < numDescriptors; i++) {
        const size_t descOffset = descriptorArrayOffset + i * 8;
        const u32 texHeaderOffset = readU32(descOffset + 0);
        const u32 clutHeaderOffset = readU32(descOffset + 4);

        if (texHeaderOffset != 0) {
            const u8* rawTex = base + texHeaderOffset;
            TPLHeader& h = unpacked->headers[i];

            h.height = readU16(texHeaderOffset + 0);
            h.width = readU16(texHeaderOffset + 2);
            h.format = readU32(texHeaderOffset + 4);
            const u32 dataOffset = readU32(texHeaderOffset + 8);
            h.data = const_cast<char*>(reinterpret_cast<const char*>(base + dataOffset));
            h.wrapS = static_cast<GXTexWrapMode>(readU32(texHeaderOffset + 12));
            h.wrapT = static_cast<GXTexWrapMode>(readU32(texHeaderOffset + 16));
            h.minFilter = static_cast<GXTexFilter>(readU32(texHeaderOffset + 20));
            h.magFilter = static_cast<GXTexFilter>(readU32(texHeaderOffset + 24));
            h.LODBias = readF32(texHeaderOffset + 28);
            h.edgeLODEnable = *(rawTex + 32);
            h.minLOD = *(rawTex + 33);
            h.maxLOD = *(rawTex + 34);
            h.unpacked = 1;

            unpacked->descriptors[i].textureHeader = &h;
        } else {
            unpacked->descriptors[i].textureHeader = nullptr;
        }

        if (clutHeaderOffset != 0) {
            const u8* rawClut = base + clutHeaderOffset;
            TPLClutHeader& c = unpacked->clutHeaders[i];

            c.numEntries = readU16(clutHeaderOffset + 0);
            c.unpacked = 1;
            c._4 = *(rawClut + 3);
            c.format = static_cast<GXTlutFmt>(readU32(clutHeaderOffset + 4));
            const u32 clutDataOffset = readU32(clutHeaderOffset + 8);
            c.data = const_cast<char*>(reinterpret_cast<const char*>(base + clutDataOffset));

            unpacked->descriptors[i].CLUTHeader = &c;
        } else {
            unpacked->descriptors[i].CLUTHeader = nullptr;
        }
    }

    ptr->descriptorArray = unpacked->descriptors.data();
    s_tplCache[ptr] = std::move(unpacked);
}

TPLDescriptorPtr TPLGet(TPLPalettePtr ptr, u32 id) {
    if (!ptr) {
        return nullptr;
    }

    TPLBind(ptr);

    if (ptr->numDescriptors == 0) {
        return nullptr;
    }

    id %= ptr->numDescriptors;
    return &ptr->descriptorArray[id];
}

#else

void TPLBind(TPLPalettePtr ptr) {
    u16 i;

    if (!ptr || (uintptr_t)ptr->descriptorArray >= (uintptr_t)ptr) {
        return;
    }

    if (ptr->versionNumber != 2142000) {
        OSPanic(__FILE__, 0x19, "invalid version number for texture palette");
    }

    ptr->descriptorArray = (TPLDescriptorPtr)((uintptr_t)ptr->descriptorArray + (uintptr_t)ptr);

    for (i = 0; i < ptr->numDescriptors; i++) {
        if (ptr->descriptorArray[i].textureHeader) {
            ptr->descriptorArray[i].textureHeader = (TPLHeaderPtr)((uintptr_t)ptr->descriptorArray[i].textureHeader + (uintptr_t)ptr);

            if (!ptr->descriptorArray[i].textureHeader->unpacked) {
                ptr->descriptorArray[i].textureHeader->data = (char*)((uintptr_t)ptr->descriptorArray[i].textureHeader->data + (uintptr_t)ptr);
                ptr->descriptorArray[i].textureHeader->unpacked = 1;
            }
        }

        if (ptr->descriptorArray[i].CLUTHeader) {
            ptr->descriptorArray[i].CLUTHeader = (TPLClutHeaderPtr)((uintptr_t)ptr->descriptorArray[i].CLUTHeader + (uintptr_t)ptr);

            if (!ptr->descriptorArray[i].CLUTHeader->unpacked) {
                ptr->descriptorArray[i].CLUTHeader->data = (char*)((uintptr_t)ptr->descriptorArray[i].CLUTHeader->data + (uintptr_t)ptr);
                ptr->descriptorArray[i].CLUTHeader->unpacked = 1;
            }
        }
    }
}

TPLDescriptorPtr TPLGet(TPLPalettePtr ptr, u32 id) {
    id %= ptr->numDescriptors;
    return &ptr->descriptorArray[id];
}

#endif

