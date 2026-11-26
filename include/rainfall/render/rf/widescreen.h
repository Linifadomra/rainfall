#pragma once

#ifndef RAINFALL_RF_WIDESCREEN_H
#define RAINFALL_RF_WIDESCREEN_H

#include "dolphin/types.h"

#define RF_WIDESCREEN_ORTHO_PILLARBOX  0
#define RF_WIDESCREEN_ORTHO_FULL_WIDTH 1

namespace rainfall::widescreen {

void setEnabled(int enabled);
int isEnabled(void);

void setBaseAspect(float aspect);
float getBaseAspect(void);

void setMaxAspect(float aspect);

void update(void);

float getAspect(void);
float getScale(void);
float adjustAspect(float baseAspect);

void setOrthoMode(int mode);
int getOrthoMode(void);

int applyOrtho(float mtx[4][4]);
int applyPerspective(float mtx[4][4]);

} // namespace rainfall::widescreen

#endif
