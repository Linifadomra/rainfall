#ifndef RAINFALL_RF_HOST_ALLOC_H
#define RAINFALL_RF_HOST_ALLOC_H

#ifdef __cplusplus

#include <cstdlib>
#include <new>

namespace rainfall {
template <typename T>
struct HostAllocator {
    using value_type = T;

    HostAllocator() noexcept { }

    template <typename U>
    HostAllocator(const rainfall::HostAllocator<U>&) noexcept { }

    T* allocate(std::size_t count)
    {
        void* ptr = std::malloc(count * sizeof(T));
        if (ptr == nullptr) {
            throw std::bad_alloc();
        }
        return static_cast<T*>(ptr);
    }

    void deallocate(T* ptr, std::size_t) noexcept { std::free(ptr); }

    template <typename U>
    bool operator==(const rainfall::HostAllocator<U>&) const noexcept { return true; }

    template <typename U>
    bool operator!=(const rainfall::HostAllocator<U>&) const noexcept { return false; }
};
} // namespace rainfall

#endif

#endif
