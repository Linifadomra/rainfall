#pragma once

#ifndef GYRO_AIM_H
#define GYRO_AIM_H

void GyroAim_SetEnabled(bool enabled);
bool GyroAim_IsEnabled(void);
void GyroAim_SetMaxAngle(float maxAngleRad);
float GyroAim_GetSensitivity(void);
void GyroAim_SetInvert(bool invertX, bool invertY);
void GyroAim_SetRollMode(bool rollMode);
bool GyroAim_IsRollMode(void);
void GyroAim_SetAiming(bool aiming);
void GyroAim_FeedRotationRate(float rx, float ry, float dt, float ax, float ay, float az);
bool GyroAim_GetStickOverride(float* outX, float* outY);
void GyroAim_ConsumeAccumulator(void);

#endif
