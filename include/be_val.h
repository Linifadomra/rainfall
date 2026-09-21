#ifndef BE_VAL_H
#define BE_VAL_H

#include "dolphin/mtx.h"
#include "dolphin/types.h"
#include "rainfall/platform/macros.h"

#ifdef PLATFORM_PC

#include <cstring>

#if defined(HOST_USES_SSYSTEM) || defined(RAINFALL_BEVAL_CXYZ)
#include "SSystem/SComponent/c_xyz.h"
#include "SSystem/SComponent/c_sxyz.h"
#else
typedef S16Vec SVec;
#endif

template<typename T>
struct be_val {
    T raw;

    operator T() const {
        if constexpr (sizeof(T) == 1) {
            return raw;
        } else if constexpr (sizeof(T) == 2) {
            u16 tmp;
            memcpy(&tmp, &raw, 2);
            tmp = BSWAP16(tmp);
            T result;
            memcpy(&result, &tmp, 2);
            return result;
        } else if constexpr (sizeof(T) == 4) {
            u32 tmp;
            memcpy(&tmp, &raw, 4);
            tmp = BSWAP32(tmp);
            T result;
            memcpy(&result, &tmp, 4);
            return result;
        } else if constexpr (sizeof(T) == 8) {
            u64 tmp;
            memcpy(&tmp, &raw, 8);
            tmp = BSWAP64(tmp);
            T result;
            memcpy(&result, &tmp, 8);
            return result;
        }
    }

    be_val& operator=(T v) {
        if constexpr (sizeof(T) == 1) {
            raw = v;
        } else if constexpr (sizeof(T) == 2) {
            u16 tmp;
            memcpy(&tmp, &v, 2);
            tmp = BSWAP16(tmp);
            memcpy(&raw, &tmp, 2);
        } else if constexpr (sizeof(T) == 4) {
            u32 tmp;
            memcpy(&tmp, &v, 4);
            tmp = BSWAP32(tmp);
            memcpy(&raw, &tmp, 4);
        } else if constexpr (sizeof(T) == 8) {
            u64 tmp;
            memcpy(&tmp, &v, 8);
            tmp = BSWAP64(tmp);
            memcpy(&raw, &tmp, 8);
        }
        return *this;
    }

    be_val& operator+=(T v) { *this = (T)(*this) + v; return *this; }
    be_val& operator-=(T v) { *this = (T)(*this) - v; return *this; }
    be_val& operator|=(T v) { *this = (T)(*this) | v; return *this; }
    be_val& operator&=(T v) { *this = (T)(*this) & v; return *this; }

    T raw_value() const { return raw; }
};

struct be_vec3 {
    be_val<f32> x, y, z;
#if defined(HOST_USES_SSYSTEM) || defined(RAINFALL_BEVAL_CXYZ)
    operator cXyz() const { return cXyz((f32)x, (f32)y, (f32)z); }
#else
    operator Vec() const { Vec v = { (f32)x, (f32)y, (f32)z }; return v; }
#endif
    be_vec3& operator=(const Vec& v) { x = v.x; y = v.y; z = v.z; return *this; }
    f32 getX() const { return x; }
    f32 getY() const { return y; }
    f32 getZ() const { return z; }
};

struct be_svec {
    be_val<s16> x, y, z;
#if defined(HOST_USES_SSYSTEM) || defined(RAINFALL_BEVAL_CXYZ)
    operator csXyz() const { return csXyz((s16)x, (s16)y, (s16)z); }
#else
    operator SVec() const { SVec v = { (s16)x, (s16)y, (s16)z }; return v; }
#endif
    be_svec& operator=(const SVec& v) { x = v.x; y = v.y; z = v.z; return *this; }
    void set(s16 oX, s16 oY, s16 oZ) { x = oX; y = oY; z = oZ; }
    s16 getX() const { return x; }
    s16 getY() const { return y; }
    s16 getZ() const { return z; }
};

#else

template<typename T>
using be_val = T;
using be_vec3 = Vec;
using be_svec = SVec;

#endif

#endif
