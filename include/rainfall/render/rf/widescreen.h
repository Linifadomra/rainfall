#pragma once

#ifndef RAINFALL_RF_WIDESCREEN_H
#define RAINFALL_RF_WIDESCREEN_H

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RF_WIDESCREEN_ORTHO_PILLARBOX  0
#define RF_WIDESCREEN_ORTHO_FULL_WIDTH 1

void rfWidescreenSetEnabled(int enabled);
int rfWidescreenIsEnabled(void);

void rfWidescreenSetBaseAspect(float aspect);
float rfWidescreenGetBaseAspect(void);

void rfWidescreenSetMaxAspect(float aspect);

void rfWidescreenUpdate(void);

float rfWidescreenGetAspect(void);
float rfWidescreenGetScale(void);
float rfWidescreenAdjustAspect(float baseAspect);

void rfWidescreenSetOrthoMode(int mode);
int rfWidescreenGetOrthoMode(void);

int rfWidescreenApplyOrtho(float mtx[4][4]);
int rfWidescreenApplyPerspective(float mtx[4][4]);

#ifdef __cplusplus
}
#endif

#endif
