#pragma once

#ifndef GYRO_AIM_H
#define GYRO_AIM_H

namespace rainfall::gyroAim {

void setEnabled(bool enabled);
bool isEnabled();
void setMaxAngle(float maxAngleRad);
float getSensitivity();
void setInvert(bool invertX, bool invertY);
void setRollMode(bool rollMode);
bool isRollMode();
void setAiming(bool aiming);
void feedRotationRate(float rx, float ry, float dt, float ax, float ay, float az);
bool getStickOverride(float* outX, float* outY);
void consumeAccumulator();

} // namespace rainfall::gyroAim

#endif
