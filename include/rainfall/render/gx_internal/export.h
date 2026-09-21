#pragma once

#if defined(_WIN32) && (defined(RAINFALL_BUILD_SHARED) || defined(RAINFALL_USE_SHARED))
  #if defined(GXLIB_BUILDING)
    #define GXLIB_API __declspec(dllexport)
  #else
    #define GXLIB_API __declspec(dllimport)
  #endif
#elif defined(RAINFALL_BUILD_SHARED) || defined(RAINFALL_USE_SHARED)
  #define GXLIB_API __attribute__((visibility("default")))
#else
  #define GXLIB_API
#endif
