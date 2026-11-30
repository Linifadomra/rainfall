#include <rainfall/input/backend/gyro/gyro_aim.h>
#include <cmath>

namespace rainfall::gyroAim {
static bool g_enabled;
static bool g_aiming;
static bool g_invertX;
static bool g_invertY;
static bool g_rollMode;
static float g_sensitivity;
static float g_rateX;
static float g_rateY;
static float g_smoothX;
static float g_smoothY;
} // namespace rainfall::gyroAim


void rainfall::gyroAim::setEnabled(bool enabled) {
    g_enabled = enabled;
}

bool rainfall::gyroAim::isEnabled() {
    return g_enabled;
}

void rainfall::gyroAim::setMaxAngle(float maxAngleRad) {
    g_sensitivity = maxAngleRad;
}

float rainfall::gyroAim::getSensitivity() {
    return g_sensitivity;
}

void rainfall::gyroAim::setInvert(bool invertX, bool invertY) {
    g_invertX = invertX;
    g_invertY = invertY;
}

void rainfall::gyroAim::setRollMode(bool rollMode) {
    g_rollMode = rollMode;
}

bool rainfall::gyroAim::isRollMode() {
    return g_rollMode;
}

void rainfall::gyroAim::setAiming(bool aiming) {
    if (!aiming && g_aiming) {
        g_smoothX = 0.0f;
        g_smoothY = 0.0f;
    }
    g_aiming = aiming;
}

void rainfall::gyroAim::feedRotationRate(float rx, float ry, float dt, float ax, float ay, float az) {
    if (!g_enabled || !g_aiming) return;
    (void)ax; (void)ay; (void)az;

    if (g_invertX) rx = -rx;
    if (g_invertY) ry = -ry;

    const float deadzone = 0.02f;
    if (fabsf(rx) < deadzone) { rx = 0.0f; g_smoothX = 0.0f; }
    if (fabsf(ry) < deadzone) { ry = 0.0f; g_smoothY = 0.0f; }

    float alpha = 1.0f - expf(-dt * 20.0f);
    g_smoothX = g_smoothX + (rx - g_smoothX) * alpha;
    g_smoothY = g_smoothY + (ry - g_smoothY) * alpha;

    g_rateX = g_smoothX;
    g_rateY = g_smoothY;
}

bool rainfall::gyroAim::getStickOverride(float* outX, float* outY) {
    if (!g_enabled || !g_aiming) return false;
    *outX = g_rateX;
    *outY = g_rateY;
    return true;
}

void rainfall::gyroAim::consumeAccumulator() {
}
