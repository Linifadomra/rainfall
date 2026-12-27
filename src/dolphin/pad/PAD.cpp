#include "rainfall/platform.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dolphin/pad.h>
#include <rainfall/input/gamepad.h>
#include <rainfall/input/pad.hpp>
#include "rainfall/input/rumble.h"

static PADStatus g_padStatus[PAD_MAX_CONTROLLERS];
static BOOL g_padInitialized = FALSE;
static u32 s_padSpec         = PAD_SPEC_5;

namespace rainfall::pad {
static s8 stickToS8(f32 value)
{
    f32 scaled = value * 127.0f;
    if (scaled > 127.0f) {
        return 127;
    }
    if (scaled < -128.0f) {
        return -128;
    }
    return (s8)scaled;
}

static constexpr PADClampRegion kClampRegion = {
    .minTrigger  = 30,
    .maxTrigger  = 180,
    .minStick    = 15,
    .maxStick    = 72,
    .xyStick     = 40,
    .minSubstick = 15,
    .maxSubstick = 59,
    .xySubstick  = 31,
    .radStick    = 56,
    .radSubstick = 44,
};

static void clampStick(s8* px, s8* py, s8 max, s8 xy, s8 min)
{
    int x = *px;
    int y = *py;
    const int signX = (x < 0) ? -1 : 1;
    const int signY = (y < 0) ? -1 : 1;
    x = (x < 0) ? -x : x;
    y = (y < 0) ? -y : y;

    x = (x <= min) ? 0 : (x - min);
    y = (y <= min) ? 0 : (y - min);

    if (x == 0 && y == 0) {
        *px = 0;
        *py = 0;
        return;
    }

    const int maxVal = max;
    const int xyVal  = xy;
    const int limit  = xyVal * maxVal;
    const int dist   = (y <= x)
        ? (xyVal * x + (maxVal - xyVal) * y)
        : (xyVal * y + (maxVal - xyVal) * x);

    if (dist > limit) {
        x = (limit * x) / dist;
        y = (limit * y) / dist;
    }

    *px = static_cast<s8>(signX * x);
    *py = static_cast<s8>(signY * y);
}

static void clampCircle(s8* px, s8* py, s8 radius, s8 min)
{
    int x = *px;
    int y = *py;

    if (x > -min && x < min) {
        x = 0;
    } else if (x > 0) {
        x -= min;
    } else {
        x += min;
    }

    if (y > -min && y < min) {
        y = 0;
    } else if (y > 0) {
        y -= min;
    } else {
        y += min;
    }

    const int rad     = radius;
    const int squared = x * x + y * y;
    if (squared > rad * rad) {
        const int length = static_cast<int>(std::sqrt(static_cast<f32>(squared)));
        x = (x * rad) / length;
        y = (y * rad) / length;
    }

    *px = static_cast<s8>(x);
    *py = static_cast<s8>(y);
}

static void clampTrigger(u8* trigger, u8 min, u8 max)
{
    if (*trigger <= min) {
        *trigger = 0;
    } else {
        if (*trigger > max) {
            *trigger = max;
        }
        *trigger = static_cast<u8>(*trigger - min);
    }
}

static void writeStatus(PADStatus* out, const rainfall::pad::Status& s)
{
    out->button       = s.button;
    out->stickX       = rainfall::pad::stickToS8(s.stickX);
    out->stickY       = rainfall::pad::stickToS8(s.stickY);
    out->substickX    = rainfall::pad::stickToS8(s.substickX);
    out->substickY    = rainfall::pad::stickToS8(s.substickY);
    out->triggerLeft  = s.triggerL;
    out->triggerRight = s.triggerR;
    out->analogA      = s.analogA;
    out->analogB      = s.analogB;
    out->err          = PAD_ERR_NONE;
}
} // namespace rainfall::pad


BOOL PADInit(void)
{
    std::memset(g_padStatus, 0, sizeof(g_padStatus));
    g_padInitialized = TRUE;
    return TRUE;
}

#if OS_BUILD_VERSION >= 20011002L
u32 PADRead(PADStatus* status)
#else
void PADRead(PADStatus* status)
#endif
{
    if (status == nullptr) {
#if OS_BUILD_VERSION >= 20011002L
        return 0;
#else
        return;
#endif
    }

    std::memset(status, 0, sizeof(PADStatus) * PAD_MAX_CONTROLLERS);
    u32 mask = 0;

    for (int i = 0; i < PAD_MAX_CONTROLLERS; i++) {
        if (i >= rainfall::pad::GetMaxChannels()) {
            status[i].err = PAD_ERR_NO_CONTROLLER;
            continue;
        }

        rainfall::pad::ISource* src = rainfall::pad::internal::getSource(i);
        if (src && src->IsConnected()) {
            rainfall::pad::Status s{};
            src->Read(&s);
            rainfall::pad::writeStatus(&status[i], s);
            mask |= (PAD_CHAN0_BIT >> i);
        } else {
            status[i].err = PAD_ERR_NO_CONTROLLER;
        }
    }

#if OS_BUILD_VERSION >= 20011002L
    return mask;
#endif
}

BOOL PADReset(u32 mask)
{
    (void)mask;
    return TRUE;
}

BOOL PADRecalibrate(u32 mask)
{
    (void)mask;
    return TRUE;
}

BOOL PADSync(void)
{
    return TRUE;
}

BOOL PADSetSpec(u32 spec)
{
    s_padSpec = spec;
    return TRUE;
}

u32 PADGetSpec(void)
{
    return s_padSpec;
}

static const uint64_t kRumbleMinPulseMs = 90;
static const uint32_t kRumbleDurationMs = 250;

static float s_rumbleStrength = 1.0f;

void pcRumbleSetStrength(float strength)
{
    s_rumbleStrength = strength < 0.0f ? 0.0f : (strength > 1.0f ? 1.0f : strength);
}

float pcRumbleGetStrength(void)
{
    return s_rumbleStrength;
}

void pcRumbleStart(rainfall::RumbleState& state, int device)
{
    if (!rainfall::input::gamepadIsConnected(device) || s_rumbleStrength <= 0.0f) {
        return;
    }
    const uint16_t magnitude = (uint16_t)(0xFFFF * s_rumbleStrength);
    rainfall::input::gamepadRumble(device, magnitude, magnitude, kRumbleDurationMs);
    state.startTime   = rainfall::platform::getTicks();
    state.on          = true;
    state.stopPending = false;
}

void pcRumbleStopSoft(rainfall::RumbleState& state, int device)
{
    if (!state.on) {
        return;
    }
    uint64_t now = rainfall::platform::getTicks();
    if (now - state.startTime >= kRumbleMinPulseMs) {
        if (rainfall::input::gamepadIsConnected(device)) {
            rainfall::input::gamepadStopRumble(device);
        }
        state.on          = false;
        state.stopPending = false;
    } else {
        state.stopPending = true;
    }
}

void pcRumbleStopHard(rainfall::RumbleState& state, int device)
{
    if (rainfall::input::gamepadIsConnected(device)) {
        rainfall::input::gamepadStopRumble(device);
    }
    state.on          = false;
    state.stopPending = false;
    state.startTime   = 0;
}

void pcRumbleTick(rainfall::RumbleState& state, int device)
{
    if (!state.on || !state.stopPending) {
        return;
    }
    if (rainfall::platform::getTicks() - state.startTime >= kRumbleMinPulseMs) {
        if (rainfall::input::gamepadIsConnected(device)) {
            rainfall::input::gamepadStopRumble(device);
        }
        state.on          = false;
        state.stopPending = false;
    }
}

void PADControlMotor(s32 chan, u32 command)
{
    rainfall::pad::ISource* src = rainfall::pad::internal::getSource(chan);
    if (src) {
        src->SetMotor(command);
    }
}

extern "C" void PC_RumbleStart(void)
{
    if (auto* src = rainfall::pad::internal::getSource(0)) {
        src->SetMotor(PAD_MOTOR_RUMBLE);
    }
}

extern "C" void PC_RumbleStop(void)
{
    if (auto* src = rainfall::pad::internal::getSource(0)) {
        src->SetMotor(PAD_MOTOR_STOP);
    }
}

extern "C" void PC_RumbleTick(void)
{
    rainfall::pad::tickAll();
}

void PADControlAllMotors(const u32* commands)
{
    if (commands == nullptr) {
        return;
    }
    for (int i = 0; i < PAD_MAX_CONTROLLERS; i++) {
        PADControlMotor(i, commands[i]);
    }
}

BOOL PADIsBarrel(s32 chan)
{
    (void)chan;
    return FALSE;
}

#if OS_BUILD_VERSION >= 20011112L
PADSamplingCallback PADSetSamplingCallback(PADSamplingCallback callback)
{
    (void)callback;
    return nullptr;
}
#else
void PADSetSamplingCallback(PADSamplingCallback callback)
{
    (void)callback;
}
#endif

void PADClamp(PADStatus* status)
{
    if (status == nullptr) {
        return;
    }

    const PADClampRegion& region = rainfall::pad::kClampRegion;
    for (int i = 0; i < PAD_MAX_CONTROLLERS; i++) {
        if (status[i].err != PAD_ERR_NONE) {
            continue;
        }

        rainfall::pad::clampStick(&status[i].stickX, &status[i].stickY,
            region.maxStick, region.xyStick, region.minStick);
        rainfall::pad::clampStick(&status[i].substickX, &status[i].substickY,
            region.maxSubstick, region.xySubstick, region.minSubstick);
        rainfall::pad::clampTrigger(&status[i].triggerLeft, region.minTrigger, region.maxTrigger);
        rainfall::pad::clampTrigger(&status[i].triggerRight, region.minTrigger, region.maxTrigger);
    }
}

void PADClampCircle(PADStatus* status)
{
    if (status == nullptr) {
        return;
    }

    const PADClampRegion& region = rainfall::pad::kClampRegion;
    for (int i = 0; i < PAD_MAX_CONTROLLERS; i++) {
        if (status[i].err != PAD_ERR_NONE) {
            continue;
        }

        rainfall::pad::clampCircle(&status[i].stickX, &status[i].stickY,
            region.radStick, region.minStick);
        rainfall::pad::clampCircle(&status[i].substickX, &status[i].substickY,
            region.radSubstick, region.minSubstick);
        rainfall::pad::clampTrigger(&status[i].triggerLeft, region.minTrigger, region.maxTrigger);
        rainfall::pad::clampTrigger(&status[i].triggerRight, region.minTrigger, region.maxTrigger);
    }
}

void PADSetAnalogMode(u32 mode)
{
    (void)mode;
}

BOOL __PADDisableRecalibration(BOOL disable)
{
    (void)disable;
    return TRUE;
}

int PADGetType(s32 chan, u32* type)
{
    (void)chan;
    if (type != nullptr) {
        *type = 0;
    }
    return 0;
}

void __PADTestSamplingRate(u32 tvmode)
{
    (void)tvmode;
}

#if OS_BUILD_VERSION >= 20011002L && OS_BUILD_VERSION < 20011217L
void __PADRefreshSamplingRate(void) {}
#endif

void PADSetSamplingRate(u32 msec)
{
    (void)msec;
}
