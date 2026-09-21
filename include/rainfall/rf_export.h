#pragma once

#ifndef RAINFALL_EXPORT_H
#define RAINFALL_EXPORT_H

#if defined(_WIN32) || defined(__CYGWIN__)
#  if defined(RAINFALL_BUILD_SHARED)
#    define RF_EXPORT __declspec(dllexport)
#  elif defined(RAINFALL_USE_SHARED)
#    define RF_EXPORT __declspec(dllimport)
#  else
#    define RF_EXPORT
#  endif
#else
#  if defined(RAINFALL_BUILD_SHARED) || defined(RAINFALL_USE_SHARED)
#    define RF_EXPORT __attribute__((visibility("default")))
#  else
#    define RF_EXPORT
#  endif
#endif

#endif
