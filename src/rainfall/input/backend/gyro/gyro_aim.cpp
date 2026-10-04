#include <rainfall/input/backend/gyro/gyro_aim.h>
#include <math.h>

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

void GyroAim_SetEnabled(bool enabled) {
    g_enabled = enabled;
}

bool GyroAim_IsEnabled(void) {
    return g_enabled;
}

void GyroAim_SetMaxAngle(float maxAngleRad) {
    g_sensitivity = maxAngleRad;
}

float GyroAim_GetSensitivity(void) {
    return g_sensitivity;
}

void GyroAim_SetInvert(bool invertX, bool invertY) {
    g_invertX = invertX;
    g_invertY = invertY;
}

void GyroAim_SetRollMode(bool rollMode) {
    g_rollMode = rollMode;
}

bool GyroAim_IsRollMode(void) {
    return g_rollMode;
}

void GyroAim_SetAiming(bool aiming) {
    if (!aiming && g_aiming) {
        g_smoothX = 0.0f;
        g_smoothY = 0.0f;
    }
    g_aiming = aiming;
}

void GyroAim_FeedRotationRate(float rx, float ry, float dt, float ax, float ay, float az) {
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

bool GyroAim_GetStickOverride(float* outX, float* outY) {
    if (!g_enabled || !g_aiming) return false;
    *outX = g_rateX;
    *outY = g_rateY;
    return true;
}

void GyroAim_ConsumeAccumulator(void) {
}
