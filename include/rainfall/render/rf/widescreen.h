#pragma once

#ifndef RAINFALL_RF_WIDESCREEN_H
#define RAINFALL_RF_WIDESCREEN_H

#include "dolphin/types.h"

#define RF_WIDESCREEN_ORTHO_PILLARBOX  0
#define RF_WIDESCREEN_ORTHO_FULL_WIDTH 1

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
