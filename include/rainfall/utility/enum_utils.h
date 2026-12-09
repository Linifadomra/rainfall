#pragma once

#include <type_traits>

namespace rainfall {

template <typename E>
constexpr std::underlying_type_t<E> toUnderlying(E value) noexcept {
    return static_cast<std::underlying_type_t<E>>(value);
}

} // namespace rainfall
