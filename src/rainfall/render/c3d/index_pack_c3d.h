#pragma once

#include <cstdint>

enum RFC3DIndexPackStatus : uint8_t {
    RF_C3D_INDEX_PACK_OK = 0,
    RF_C3D_INDEX_PACK_INVALID_ARGUMENT = 1,
    RF_C3D_INDEX_PACK_OUT_OF_RANGE = 2,
};

struct RFC3DIndexPackResult {
    RFC3DIndexPackStatus status;
    uint32_t written;
    uint32_t badIndex;
};

inline RFC3DIndexPackResult rfC3DPackIndicesU16(
    const uint32_t* source, uint32_t count, uint32_t baseVertex,
    uint32_t vertexCount, uint16_t* destination) noexcept {
    if ((count != 0 && (source == nullptr || destination == nullptr)) ||
        vertexCount > 65535u) {
        return {RF_C3D_INDEX_PACK_INVALID_ARGUMENT, 0, 0};
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t index = source[i];
        if (index < baseVertex || index - baseVertex >= vertexCount) {
            return {RF_C3D_INDEX_PACK_OUT_OF_RANGE, i, index};
        }
        destination[i] = static_cast<uint16_t>(index - baseVertex);
    }
    return {RF_C3D_INDEX_PACK_OK, count, 0};
}

inline RFC3DIndexPackResult rfC3DPackIndicesU16Window(
    const uint32_t* source, uint32_t count, uint32_t baseVertex,
    uint32_t vertexCount, uint32_t windowBase, uint16_t* destination) noexcept {
    if ((count != 0 && (source == nullptr || destination == nullptr)) ||
        windowBase > baseVertex || vertexCount > 65535u ||
        baseVertex - windowBase > 65535u - vertexCount) {
        return {RF_C3D_INDEX_PACK_INVALID_ARGUMENT, 0, 0};
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t index = source[i];
        if (index < baseVertex || index - baseVertex >= vertexCount) {
            return {RF_C3D_INDEX_PACK_OUT_OF_RANGE, i, index};
        }
        destination[i] = static_cast<uint16_t>(index - windowBase);
    }
    return {RF_C3D_INDEX_PACK_OK, count, 0};
}
