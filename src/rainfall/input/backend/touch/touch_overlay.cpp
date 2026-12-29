#include "rainfall/input/backend/touch/touch_overlay.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <rainfall/input/backend/gyro/gyro_aim.h>

namespace rainfall::touchOverlay {
enum {
    VBTN_A = 0, VBTN_B, VBTN_X, VBTN_Y,
    VBTN_BACK, VBTN_GUIDE, VBTN_START,
    VBTN_LS, VBTN_RS,
    VBTN_LB, VBTN_RB,
    VBTN_DUP, VBTN_DDOWN, VBTN_DLEFT, VBTN_DRIGHT,
};

enum { VAXIS_LX = 0, VAXIS_LY, VAXIS_RX, VAXIS_RY, VAXIS_LT, VAXIS_RT };

enum ControlKind { CK_BUTTON, CK_STICK, CK_CSTICK, CK_TRIGGER };

struct Control {
    ControlKind kind;
    int vbtn;
    int controlId;
    float cx, cy;
    float radius;
    int touchId;
};

static constexpr float kDesignWidth = 1280.0f;
static constexpr float kDesignHeight = 720.0f;

static std::atomic<SDL_JoystickID> s_virtualId{0};
static SDL_Joystick* s_virtualJoy = nullptr;

static Control s_controls[32];
static int s_controlCount = 0;
static int s_leftStickIdx = -1;
static int s_rightStickIdx = -1;
static float s_screenW = 0.0f;
static float s_screenH = 0.0f;

static void addButton(int controlId, int vbtn, float x, float y, float r) {
    Control& c = s_controls[s_controlCount++];
    c.kind = CK_BUTTON;
    c.vbtn = vbtn;
    c.controlId = controlId;
    c.cx = x; c.cy = y;
    c.radius = r;
    c.touchId = -1;
}

static void addTrigger(int controlId, int axis, float x, float y, float r) {
    Control& c = s_controls[s_controlCount++];
    c.kind = CK_TRIGGER;
    c.vbtn = axis;
    c.controlId = controlId;
    c.cx = x; c.cy = y;
    c.radius = r;
    c.touchId = -1;
}

static void addStick(int controlId, float x, float y, float r, bool isCStick) {
    Control& c = s_controls[s_controlCount++];
    c.kind = isCStick ? CK_CSTICK : CK_STICK;
    c.vbtn = 0;
    c.controlId = controlId;
    c.cx = x; c.cy = y;
    c.radius = r;
    c.touchId = -1;
}

static void rebuildLayout(float w, float h, float L, float T, float R, float B) {
    s_controlCount = 0;
    s_leftStickIdx = s_rightStickIdx = -1;

    const float s = std::min(w / kDesignWidth, h / kDesignHeight);

    addStick(TOUCH_CTRL_LSTICK, L + 120 * s, h - B - 120 * s, 70 * s, false);
    s_leftStickIdx = s_controlCount - 1;

    addStick(TOUCH_CTRL_CSTICK, w - R - 280 * s, h - B - 120 * s, 75 * s, true);
    s_rightStickIdx = s_controlCount - 1;

    const float ax = w - R - 160 * s;
    const float ay = h - B - 150 * s;
    addButton(TOUCH_CTRL_A,     VBTN_A,     ax,           ay,           68 * s);
    addButton(TOUCH_CTRL_B,     VBTN_B,     ax - 118 * s, ay + 48 * s,  44 * s);
    addButton(TOUCH_CTRL_X,     VBTN_X,     ax + 122 * s, ay - 16 * s,  50 * s);
    addButton(TOUCH_CTRL_Y,     VBTN_Y,     ax - 14 * s,  ay - 126 * s, 50 * s);

    addTrigger(TOUCH_CTRL_LTRIG, VAXIS_LT,  L + 90 * s,     T + 165 * s, 60 * s);
    addTrigger(TOUCH_CTRL_RTRIG, VAXIS_RT,  w - R - 90 * s, T + 165 * s, 60 * s);
    addButton(TOUCH_CTRL_Z,     VBTN_RB,    w - R - 90 * s, T + 262 * s, 42 * s);

    addButton(TOUCH_CTRL_BACK,  VBTN_BACK,  w * 0.5f - 46 * s, T + 34 * s, 32 * s);
    addButton(TOUCH_CTRL_START, VBTN_START, w * 0.5f + 46 * s, T + 34 * s, 32 * s);

    const float dx = L + 340 * s;
    const float dy = T + 190 * s;
    const float ds = 54 * s;
    addButton(TOUCH_CTRL_DPAD_UP,    VBTN_DUP,    dx,      dy - ds, ds * 0.52f);
    addButton(TOUCH_CTRL_DPAD_DOWN,  VBTN_DDOWN,  dx,      dy + ds, ds * 0.52f);
    addButton(TOUCH_CTRL_DPAD_LEFT,  VBTN_DLEFT,  dx - ds, dy,      ds * 0.52f);
    addButton(TOUCH_CTRL_DPAD_RIGHT, VBTN_DRIGHT, dx + ds, dy,      ds * 0.52f);
}

static int controlAt(float px, float py) {
    for (int i = 0; i < s_controlCount; i++) {
        const Control& c = s_controls[i];
        if (c.kind == CK_STICK || c.kind == CK_CSTICK) continue;
        float dx = px - c.cx;
        float dy = py - c.cy;
        if (dx * dx + dy * dy <= c.radius * c.radius) return i;
    }
    int idx = (px < s_screenW * 0.5f) ? s_leftStickIdx : s_rightStickIdx;
    if (idx < 0) return -1;
    if (s_controls[idx].touchId != -1) return -1;
    return idx;
}

static void updateStick(int idx, float px, float py) {
    Control& c = s_controls[idx];
    float dx = px - c.cx;
    float dy = py - c.cy;
    float len = sqrtf(dx * dx + dy * dy);
    float nx = dx, ny = dy;
    if (len > c.radius && len > 0.0f) {
        nx = dx / len * c.radius;
        ny = dy / len * c.radius;
    }
    int ax = (c.kind == CK_STICK) ? VAXIS_LX : VAXIS_RX;
    int ay = (c.kind == CK_STICK) ? VAXIS_LY : VAXIS_RY;
    SDL_SetJoystickVirtualAxis(s_virtualJoy, ax, (Sint16)(nx / c.radius * 32767.0f));
    SDL_SetJoystickVirtualAxis(s_virtualJoy, ay, (Sint16)(ny / c.radius * 32767.0f));
}

static void releaseStick(int idx) {
    const Control& c = s_controls[idx];
    int ax = (c.kind == CK_STICK) ? VAXIS_LX : VAXIS_RX;
    int ay = (c.kind == CK_STICK) ? VAXIS_LY : VAXIS_RY;
    SDL_SetJoystickVirtualAxis(s_virtualJoy, ax, 0);
    SDL_SetJoystickVirtualAxis(s_virtualJoy, ay, 0);
}
} // namespace rainfall::touchOverlay


void rainfall::touchOverlay::install() {
    if (s_virtualId.load(std::memory_order_acquire) != 0) return;
    if (!SDL_WasInit(SDL_INIT_GAMEPAD) && !SDL_InitSubSystem(SDL_INIT_GAMEPAD)) return;

    SDL_VirtualJoystickDesc desc;
    SDL_memset(&desc, 0, sizeof(desc));
    desc.version = sizeof(desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = 6;
    desc.nbuttons = 15;
    desc.name = "Touch Controller";

    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    if (id == 0) return;
    s_virtualId.store(id, std::memory_order_release);
    s_virtualJoy = SDL_OpenJoystick(id);
}

void rainfall::touchOverlay::shutdown() {
    if (s_virtualJoy) {
        SDL_CloseJoystick(s_virtualJoy);
        s_virtualJoy = nullptr;
    }
    const SDL_JoystickID id = s_virtualId.exchange(0, std::memory_order_acq_rel);
    if (id != 0) {
        SDL_DetachVirtualJoystick(id);
    }
}

void rainfall::touchOverlay::setVisible(bool) {}

void rainfall::touchOverlay::resetState() {
    if (!s_virtualJoy) return;
    SDL_SetJoystickVirtualAxis(s_virtualJoy, VAXIS_LX, 0);
    SDL_SetJoystickVirtualAxis(s_virtualJoy, VAXIS_LY, 0);
    SDL_SetJoystickVirtualAxis(s_virtualJoy, VAXIS_RX, 0);
    SDL_SetJoystickVirtualAxis(s_virtualJoy, VAXIS_RY, 0);
    SDL_SetJoystickVirtualAxis(s_virtualJoy, VAXIS_LT, SDL_JOYSTICK_AXIS_MIN);
    SDL_SetJoystickVirtualAxis(s_virtualJoy, VAXIS_RT, SDL_JOYSTICK_AXIS_MIN);
    for (int b = 0; b < 15; b++) {
        SDL_SetJoystickVirtualButton(s_virtualJoy, b, false);
    }
    for (int i = 0; i < s_controlCount; i++) {
        s_controls[i].touchId = -1;
    }
}

void rainfall::touchOverlay::setScreenSize(float w, float h, float safeL, float safeT, float safeR, float safeB) {
    s_screenW = w;
    s_screenH = h;
    rebuildLayout(w, h, safeL, safeT, safeR, safeB);
}

void rainfall::touchOverlay::onTouchDown(int touchId, float x, float y) {
    int idx = controlAt(x, y);
    if (idx < 0) return;
    Control& c = s_controls[idx];
    c.touchId = touchId;

    if (c.kind == CK_BUTTON) {
        SDL_SetJoystickVirtualButton(s_virtualJoy, c.vbtn, true);
    } else if (c.kind == CK_TRIGGER) {
        SDL_SetJoystickVirtualAxis(s_virtualJoy, c.vbtn, 32767);
    } else {
        c.cx = x;
        c.cy = y;
        updateStick(idx, x, y);
    }
}

void rainfall::touchOverlay::onTouchMove(int touchId, float x, float y) {
    for (int i = 0; i < s_controlCount; i++) {
        Control& c = s_controls[i];
        if (c.touchId != touchId) continue;
        if (c.kind == CK_STICK || c.kind == CK_CSTICK) {
            updateStick(i, x, y);
        }
        return;
    }
}

void rainfall::touchOverlay::onTouchUp(int touchId) {
    for (int i = 0; i < s_controlCount; i++) {
        Control& c = s_controls[i];
        if (c.touchId != touchId) continue;
        if (c.kind == CK_BUTTON) {
            SDL_SetJoystickVirtualButton(s_virtualJoy, c.vbtn, false);
        } else if (c.kind == CK_TRIGGER) {
            SDL_SetJoystickVirtualAxis(s_virtualJoy, c.vbtn, SDL_JOYSTICK_AXIS_MIN);
        } else {
            releaseStick(i);
        }
        c.touchId = -1;
        return;
    }
}

void rainfall::touchOverlay::feedGyro(float rx, float ry, float dt) {
    rainfall::gyroAim::feedRotationRate(rx, ry, dt, 0.0f, 0.0f, 0.0f);
}

int rainfall::touchOverlay::getControlCount() { return s_controlCount; }

void rainfall::touchOverlay::getControlRect(int idx, TouchOverlay_ControlRect* out) {
    if (!out) return;
    if (idx < 0 || idx >= s_controlCount) {
        out->x = out->y = out->w = out->h = 0;
        out->controlId = -1;
        return;
    }
    const Control& c = s_controls[idx];
    float diam = c.radius * 2;
    out->x = c.cx - c.radius;
    out->y = c.cy - c.radius;
    out->w = diam;
    out->h = diam;
    out->controlId = c.controlId;
}

std::uint32_t rainfall::touchOverlay::getVirtualJoystickId() {
    return static_cast<std::uint32_t>(s_virtualId.load(std::memory_order_acquire));
}
