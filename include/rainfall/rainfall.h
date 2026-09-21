#pragma once
#ifndef RAINFALL_H
#define RAINFALL_H

#include <dolphin/types.h>
#include <dolphin/gx.h>
#include <dolphin/gx/GXEnum.h>
#include <rainfall/render/gx_internal/struct.h>
#include <rainfall/render/gx_internal/state.h>
#include <rainfall/render/gx_internal/internal.h>
#include <rainfall/render/gx_internal/shader.h>
#include <rainfall/render/gx_internal/draw.h>
#include <rainfall/render/gx_internal/texture.h>
#include <rainfall/render/gpu/gpu.h>
#if HAS_SDL3_GPU
#include <rainfall/render/gpu/gpu_pipeline.h>
#endif
#include <rainfall/render/texture/texture_cache.h>
#include <rainfall/render/rf/renderer.h>
#include <rainfall/render/rf/splash.h>

#endif
