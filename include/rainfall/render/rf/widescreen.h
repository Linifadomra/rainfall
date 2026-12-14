#pragma once

#ifndef RAINFALL_RF_WIDESCREEN_H
#define RAINFALL_RF_WIDESCREEN_H

#include "dolphin/types.h"

namespace rainfall::widescreen {
inline constexpr int kOrthoPillarbox = 0;
inline constexpr int kOrthoFullWidth = 1;
} // namespace rainfall::widescreen

namespace rainfall::widescreen {

void setEnabled(int enabled);
int isEnabled();

void setBaseAspect(float aspect);
float getBaseAspect();

void setMaxAspect(float aspect);

void update();

float getAspect();
float getScale();
float adjustAspect(float baseAspect);

void setOrthoMode(int mode);
int getOrthoMode();

int applyOrtho(float mtx[4][4]);
int applyPerspective(float mtx[4][4]);

} // namespace rainfall::widescreen

#endif
