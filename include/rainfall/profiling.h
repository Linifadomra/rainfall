#pragma once

#ifndef RAINFALL_PROFILING_H
#define RAINFALL_PROFILING_H

#ifdef RAINFALL_USE_TRACY
#include <tracy/Tracy.hpp>
#define RF_FRAME_MARK FrameMark
#define RF_FRAME_MARK_NAMED(name) FrameMarkNamed(name)
#define RF_ZONE_SCOPED ZoneScoped
#define RF_ZONE_NAMED(name) ZoneScopedN(name)
#define RF_ZONE_TEXT(txt, sz) ZoneText(txt, sz)
#define RF_ZONE_VALUE(v) ZoneValue(v)
#define RF_PLOT(name, v) TracyPlot(name, v)
#define RF_MESSAGE(txt) TracyMessageL(txt)
#else
#define RF_FRAME_MARK
#define RF_FRAME_MARK_NAMED(name)
#define RF_ZONE_SCOPED
#define RF_ZONE_NAMED(name)
#define RF_ZONE_TEXT(txt, sz)
#define RF_ZONE_VALUE(v)
#define RF_PLOT(name, v)
#define RF_MESSAGE(txt)
#endif

#endif
