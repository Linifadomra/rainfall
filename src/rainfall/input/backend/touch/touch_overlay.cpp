#include "rainfall/input/backend/touch/touch_overlay.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <rainfall/input/backend/gyro/gyro_aim.h>

enum {
    VBTN_A = 0, VBTN_B, VBTN_X, VBTN_Y,
    VBTN_BACK, VBTN_GUIDE, VBTN_START,
    VBTN_LS, VBTN_RS,
    VBTN_LB, VBTN_RB,
    VBTN_DUP, VBTN_DDOWN, VBTN_DLEFT, VBTN_DRIGHT,
};

enum { VAXIS_LX = 0, VAXIS_LY, VAXIS_RX, VAXIS_RY, VAXIS_LT, VAXIS_RT };

enum ControlKind { CK_BUTTON, CK_STICK, CK_CSTICK, CK_TRIGGER, CK_TOGGLE };

struct Control {
    ControlKind kind;
    int vbtn;
    int controlId;
    float cx, cy;
    float radius;
    SDL_FingerID touchId;
    float tx, ty;
};

static SDL_JoystickID s_virtualId = 0;
static SDL_Joystick* s_virtualJoy = nullptr;

static Control s_controls[32];
static int s_controlCount = 0;
static int s_leftStickIdx = -1;
static int s_rightStickIdx = -1;
static float s_screenW = 0.0f;
static float s_screenH = 0.0f;
static constexpr float kLayoutDensity = 3.0f;
static constexpr float kLayoutScale = 1.4f;
static constexpr float kTabletHeight = 500.0f;
static constexpr float kThumbInsetX = 230.0f;
static constexpr float kThumbInsetY = 260.0f;
static constexpr float kArcRadius = 140.0f;
static constexpr float kMenuRadius = 260.0f;
static bool s_dpadHidden = true;
static SDL_Mutex* s_lock = nullptr;

static void addButton(int controlId, int vbtn, float x, float y, float r) {
    Control& c = s_controls[s_controlCount++];
    c.kind = CK_BUTTON;
    c.vbtn = vbtn;
    c.controlId = controlId;
    c.cx = x; c.cy = y;
    c.radius = r;
    c.touchId = 0;
}

static void addTrigger(int controlId, int axis, float x, float y, float r) {
    Control& c = s_controls[s_controlCount++];
    c.kind = CK_TRIGGER;
    c.vbtn = axis;
    c.controlId = controlId;
    c.cx = x; c.cy = y;
    c.radius = r;
    c.touchId = 0;
}

static void addStick(int controlId, float x, float y, float r, bool isCStick) {
    Control& c = s_controls[s_controlCount++];
    c.kind = isCStick ? CK_CSTICK : CK_STICK;
    c.vbtn = 0;
    c.controlId = controlId;
    c.cx = x; c.cy = y;
    c.radius = r;
    c.touchId = 0;
}

static void addToggle(int controlId, float x, float y, float r) {
    Control& c = s_controls[s_controlCount++];
    c.kind = CK_TOGGLE;
    c.vbtn = 0;
    c.controlId = controlId;
    c.cx = x; c.cy = y;
    c.radius = r;
    c.touchId = 0;
}

static void placeOnArc(int controlId, float cx, float cy, float radius, float degrees) {
    float rad = degrees * SDL_PI_F / 180.0f;
    for (int i = 0; i < s_controlCount; i++) {
        if (s_controls[i].controlId != controlId) continue;
        s_controls[i].cx = cx + radius * SDL_cosf(rad);
        s_controls[i].cy = cy - radius * SDL_sinf(rad);
    }
}

static void applyTabletLayout(float w, float h, float L, float R, float B) {
    float rx = w - R - kThumbInsetX;
    float lx = L + kThumbInsetX;
    float y = h - B - kThumbInsetY;

    placeOnArc(TOUCH_CTRL_A, rx, y, 0, 0);
    placeOnArc(TOUCH_CTRL_B, rx, y, kArcRadius, 215);
    placeOnArc(TOUCH_CTRL_Y, rx, y, kArcRadius, 115);
    placeOnArc(TOUCH_CTRL_X, rx, y, kArcRadius, 25);
    placeOnArc(TOUCH_CTRL_Z, rx, y, kArcRadius, 70);
    placeOnArc(TOUCH_CTRL_START, rx, y, kMenuRadius, 150);
    placeOnArc(TOUCH_CTRL_BACK, lx, y, kMenuRadius, 30);

    float sy = y - 250;
    placeOnArc(TOUCH_CTRL_RTRIG, rx + 60, sy, 0, 0);
    placeOnArc(TOUCH_CTRL_LTRIG, lx - 140, sy, 0, 0);

    float dx = lx - 40;
    float dy = h - B - 140;
    placeOnArc(TOUCH_CTRL_DPAD_UP, dx, dy, 48, 90);
    placeOnArc(TOUCH_CTRL_DPAD_DOWN, dx, dy, 48, 270);
    placeOnArc(TOUCH_CTRL_DPAD_LEFT, dx, dy, 48, 180);
    placeOnArc(TOUCH_CTRL_DPAD_RIGHT, dx, dy, 48, 0);
    placeOnArc(TOUCH_CTRL_DPAD_TOGGLE, dx, h - B - 20, 0, 0);
}

static void rebuildLayout(float w, float h, float L, float T, float R, float B, bool tablet) {
    s_controlCount = 0;
    s_leftStickIdx = s_rightStickIdx = -1;

    addStick(TOUCH_CTRL_LSTICK, L + 120, h - B - 120, 70, false);
    s_leftStickIdx = s_controlCount - 1;

    addStick(TOUCH_CTRL_CSTICK, w - R - 280, h - B - 120, 75, true);
    s_rightStickIdx = s_controlCount - 1;

    float ax = w - R - 60;
    float ay = h - B - 100;
    addButton(TOUCH_CTRL_A,     VBTN_A,     ax,          ay,        110 * 0.55f);
    addButton(TOUCH_CTRL_B,     VBTN_B,     ax - 90,     ay - 20,    75 * 0.55f);
    addButton(TOUCH_CTRL_X,     VBTN_X,     ax + 10,     ay - 95,    70 * 0.55f);
    addButton(TOUCH_CTRL_Y,     VBTN_Y,     ax - 85,     ay - 110,   70 * 0.55f);
    addButton(TOUCH_CTRL_Z,     VBTN_RB,    w - R - 40,  T + 60,     70 * 0.55f);
    addButton(TOUCH_CTRL_START, VBTN_START, w * 0.5f,    T + 40,     55 * 0.55f);
    addButton(TOUCH_CTRL_BACK,  VBTN_BACK,  w * 0.5f - 90, T + 40,   55 * 0.55f);
    addTrigger(TOUCH_CTRL_LTRIG, VAXIS_LT,  L + 40,      T + 60,     80 * 0.55f);
    addTrigger(TOUCH_CTRL_RTRIG, VAXIS_RT,  w - R - 130, T + 60,     80 * 0.55f);

    float dx = L + 250;
    float dy = T + 140;
    float ds = 48;
    addButton(TOUCH_CTRL_DPAD_UP,    VBTN_DUP,    dx,        dy - ds, ds * 0.55f);
    addButton(TOUCH_CTRL_DPAD_DOWN,  VBTN_DDOWN,  dx,        dy + ds, ds * 0.55f);
    addButton(TOUCH_CTRL_DPAD_LEFT,  VBTN_DLEFT,  dx - ds,   dy,      ds * 0.55f);
    addButton(TOUCH_CTRL_DPAD_RIGHT, VBTN_DRIGHT, dx + ds,   dy,      ds * 0.55f);
    addToggle(TOUCH_CTRL_DPAD_TOGGLE, dx, 33, 50);

    if (tablet) applyTabletLayout(w, h, L, R, B);
}

static int controlAt(float px, float py) {
    for (int i = 0; i < s_controlCount; i++) {
        const Control& c = s_controls[i];
        if (c.kind == CK_STICK || c.kind == CK_CSTICK) continue;
        if (s_dpadHidden && c.controlId >= TOUCH_CTRL_DPAD_UP && c.controlId <= TOUCH_CTRL_DPAD_RIGHT) continue;
        float dx = px - c.cx;
        float dy = py - c.cy;
        if (dx * dx + dy * dy <= c.radius * c.radius) return i;
    }
    int idx = (px < s_screenW * 0.5f) ? s_leftStickIdx : s_rightStickIdx;
    if (idx < 0) return -1;
    if (s_controls[idx].touchId != 0) return -1;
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
    c.tx = c.cx + nx;
    c.ty = c.cy + ny;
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

void TouchOverlay_Install(void) {
    if (s_virtualId != 0) return;
    if (!SDL_WasInit(SDL_INIT_GAMEPAD) && !SDL_InitSubSystem(SDL_INIT_GAMEPAD)) return;
    s_lock = SDL_CreateMutex();

    SDL_VirtualJoystickDesc desc;
    SDL_memset(&desc, 0, sizeof(desc));
    desc.version = sizeof(desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = 6;
    desc.nbuttons = 15;
    desc.name = "Touch Controller";

    s_virtualId = SDL_AttachVirtualJoystick(&desc);
    if (s_virtualId == 0) return;
    s_virtualJoy = SDL_OpenJoystick(s_virtualId);
}

void TouchOverlay_Shutdown(void) {
    if (s_virtualJoy) {
        SDL_CloseJoystick(s_virtualJoy);
        s_virtualJoy = nullptr;
    }
    if (s_virtualId != 0) {
        SDL_DetachVirtualJoystick(s_virtualId);
        s_virtualId = 0;
    }
    SDL_DestroyMutex(s_lock);
    s_lock = nullptr;
}

void TouchOverlay_SetVisible(bool) {}

static void releaseAll() {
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
        s_controls[i].touchId = 0;
    }
}

void TouchOverlay_ResetState(void) {
    SDL_LockMutex(s_lock);
    releaseAll();
    SDL_UnlockMutex(s_lock);
}

void TouchOverlay_SetScreenSize(float w, float h, float safeL, float safeT, float safeR, float safeB, float density) {
    SDL_LockMutex(s_lock);
    releaseAll();
    s_screenW = w;
    s_screenH = h;
    float k = density / kLayoutDensity * kLayoutScale;
    rebuildLayout(w / k, h / k, safeL / k, safeT / k, safeR / k, safeB / k, h / density > kTabletHeight);
    for (int i = 0; i < s_controlCount; i++) {
        s_controls[i].cx *= k;
        s_controls[i].cy *= k;
        s_controls[i].radius *= k;
    }
    SDL_UnlockMutex(s_lock);
}

static void touchDown(SDL_FingerID touchId, float x, float y) {
    int idx = controlAt(x, y);
    if (idx < 0) return;
    Control& c = s_controls[idx];
    c.touchId = touchId;
    if (c.kind == CK_TOGGLE) {
        s_dpadHidden = !s_dpadHidden;
        return;
    }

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

static void touchMove(SDL_FingerID touchId, float x, float y) {
    for (int i = 0; i < s_controlCount; i++) {
        Control& c = s_controls[i];
        if (c.touchId != touchId) continue;
        if (c.kind == CK_STICK || c.kind == CK_CSTICK) {
            updateStick(i, x, y);
        }
        return;
    }
}

static void touchUp(SDL_FingerID touchId) {
    for (int i = 0; i < s_controlCount; i++) {
        Control& c = s_controls[i];
        if (c.touchId != touchId) continue;
        if (c.kind == CK_BUTTON) {
            SDL_SetJoystickVirtualButton(s_virtualJoy, c.vbtn, false);
        } else if (c.kind == CK_TRIGGER) {
            SDL_SetJoystickVirtualAxis(s_virtualJoy, c.vbtn, SDL_JOYSTICK_AXIS_MIN);
        } else if (c.kind != CK_TOGGLE) {
            releaseStick(i);
        }
        c.touchId = 0;
        return;
    }
}

static void processFinger(Uint32 type, const SDL_TouchFingerEvent& finger) {
    float x = finger.x * s_screenW;
    float y = finger.y * s_screenH;
    if (type == SDL_EVENT_FINGER_DOWN) {
        touchDown(finger.fingerID, x, y);
    } else if (type == SDL_EVENT_FINGER_MOTION) {
        touchMove(finger.fingerID, x, y);
    } else {
        touchUp(finger.fingerID);
    }
}

bool TouchOverlay_ProcessEvent(void* eventPtr) {
    if (!s_virtualJoy) return false;
    SDL_Event* event = static_cast<SDL_Event*>(eventPtr);

    switch (event->type) {
        case SDL_EVENT_MOUSE_MOTION:
            return event->motion.which == SDL_TOUCH_MOUSEID;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            return event->button.which == SDL_TOUCH_MOUSEID;
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            SDL_LockMutex(s_lock);
            processFinger(event->type, event->tfinger);
            SDL_UnlockMutex(s_lock);
            return true;
        default:
            return false;
    }
}

bool TouchOverlay_IsDpadVisible(void) { return !s_dpadHidden; }

void TouchOverlay_FeedGyro(float rx, float ry, float dt) {
    GyroAim_FeedRotationRate(rx, ry, dt, 0.0f, 0.0f, 0.0f);
}

int TouchOverlay_GetControlCount(void) { return s_controlCount; }

void TouchOverlay_GetControlRect(int idx, TouchOverlay_ControlRect* out) {
    if (!out) return;
    SDL_LockMutex(s_lock);
    if (idx < 0 || idx >= s_controlCount) {
        out->x = out->y = out->w = out->h = 0;
        out->controlId = -1;
        SDL_UnlockMutex(s_lock);
        return;
    }
    const Control& c = s_controls[idx];
    float diam = c.radius * 2;
    out->x = c.cx - c.radius;
    out->y = c.cy - c.radius;
    out->w = diam;
    out->h = diam;
    out->controlId = c.controlId;
    out->pressed = c.touchId != 0;
    out->thumbX = c.tx;
    out->thumbY = c.ty;
    SDL_UnlockMutex(s_lock);
}
