#pragma once

#include <cstddef>

namespace rainfall::memoryrange {
bool memoryIsReadable(const void* ptr, size_t len);
void registerReadableRange(const void* base, size_t size);
} // namespace rainfall::memoryrange
