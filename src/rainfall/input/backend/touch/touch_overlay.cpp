#include "rainfall/input/backend/touch/touch_overlay.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cmath>
#include <mutex>
#include <span>
#include <string>

namespace rainfall::touch {

namespace {

constexpr int kMaxControls = 32;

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
    ControlId controlId;
    float cx, cy;
    float radius;
    SDL_FingerID touchId = 0;
    float thumbX = 0.0f, thumbY = 0.0f;
};

constexpr int kControlIds = static_cast<int>(ControlId::DpadToggle) + 1;
constexpr float kLayoutDensity = 3.0f;
constexpr float kLayoutScale = 1.4f;
constexpr float kTabletHeight = 500.0f;
constexpr float kThumbInsetX = 230.0f;
constexpr float kThumbInsetY = 260.0f;
constexpr float kArcRadius = 140.0f;
constexpr float kMenuRadius = 260.0f;
constexpr float kToggleWidth = 72.0f;
constexpr float kToggleHeight = 36.0f;
constexpr Uint64 kIdleFadeAfterMs = 2000;
constexpr float kIdleAlpha = 0.3f;
constexpr float kMinAlpha = 0.01f;
constexpr int kNoInput = -1;

struct Look {
    std::string image;
    std::string label;
    float alpha;
    float fade;
};

SDL_JoystickID s_virtualId = 0;
SDL_Joystick* s_virtualJoy = nullptr;

Control s_controls[kMaxControls];
int s_controlCount = 0;
int s_leftStickIdx = -1;
int s_rightStickIdx = -1;
float s_screenW = 0.0f;
float s_screenH = 0.0f;
float s_scale = 1.0f;
bool s_dpadHidden = true;
std::array<Look, kControlIds> s_looks;
float s_overlayAlpha = 1.0f;
Uint64 s_lastTouchMs = 0;
std::mutex s_mutex;

Look& lookOf(ControlId id) {
    return s_looks[static_cast<int>(id)];
}

bool isDpad(ControlId controlId) {
    return controlId >= ControlId::DpadUp && controlId <= ControlId::DpadRight;
}

bool isStick(const Control& c) {
    return c.kind == CK_STICK || c.kind == CK_CSTICK;
}

void add(ControlKind kind, ControlId controlId, int input, float x, float y, float r) {
    s_controls[s_controlCount++] = {.kind = kind, .vbtn = input, .controlId = controlId, .cx = x, .cy = y, .radius = r};
}

void placeOnArc(ControlId controlId, float cx, float cy, float radius, float degrees) {
    float rad = degrees * SDL_PI_F / 180.0f;
    for (int i = 0; i < s_controlCount; i++) {
        if (s_controls[i].controlId != controlId) continue;
        s_controls[i].cx = cx + radius * SDL_cosf(rad);
        s_controls[i].cy = cy - radius * SDL_sinf(rad);
    }
}

void applyTabletLayout(float w, float h, float L, float R, float B) {
    float rx = w - R - kThumbInsetX;
    float lx = L + kThumbInsetX;
    float y = h - B - kThumbInsetY;

    placeOnArc(ControlId::A, rx, y, 0, 0);
    placeOnArc(ControlId::B, rx, y, kArcRadius, 215);
    placeOnArc(ControlId::Y, rx, y, kArcRadius, 115);
    placeOnArc(ControlId::X, rx, y, kArcRadius, 25);
    placeOnArc(ControlId::Z, rx, y, kArcRadius, 70);
    placeOnArc(ControlId::Start, rx, y, kMenuRadius, 150);
    placeOnArc(ControlId::Back, lx, y, kMenuRadius, 30);

    float sy = y - 250;
    placeOnArc(ControlId::RTrigger, rx + 60, sy, 0, 0);
    placeOnArc(ControlId::LTrigger, lx - 140, sy, 0, 0);

    float dx = lx - 40;
    float dy = h - B - 140;
    placeOnArc(ControlId::DpadUp, dx, dy, 48, 90);
    placeOnArc(ControlId::DpadDown, dx, dy, 48, 270);
    placeOnArc(ControlId::DpadLeft, dx, dy, 48, 180);
    placeOnArc(ControlId::DpadRight, dx, dy, 48, 0);
    placeOnArc(ControlId::DpadToggle, dx, h - B - 20, 0, 0);
}

void rebuildLayout(float w, float h, float L, float T, float R, float B, bool tablet) {
    s_controlCount = 0;
    s_leftStickIdx = s_rightStickIdx = -1;

    add(CK_STICK, ControlId::LStick, kNoInput, L + 120, h - B - 120, 70);
    s_leftStickIdx = s_controlCount - 1;

    add(CK_CSTICK, ControlId::CStick, kNoInput, w - R - 280, h - B - 120, 75);
    s_rightStickIdx = s_controlCount - 1;

    float ax = w - R - 60;
    float ay = h - B - 100;
    add(CK_BUTTON,  ControlId::A,        VBTN_A,     ax,            ay,       110 * 0.55f);
    add(CK_BUTTON,  ControlId::B,        VBTN_B,     ax - 90,       ay - 20,  75 * 0.55f);
    add(CK_BUTTON,  ControlId::X,        VBTN_X,     ax + 10,       ay - 95,  70 * 0.55f);
    add(CK_BUTTON,  ControlId::Y,        VBTN_Y,     ax - 85,       ay - 110, 70 * 0.55f);
    add(CK_BUTTON,  ControlId::Z,        VBTN_RB,    w - R - 40,    T + 60,   70 * 0.55f);
    add(CK_BUTTON,  ControlId::Start,    VBTN_START, w * 0.5f,      T + 40,   55 * 0.55f);
    add(CK_BUTTON,  ControlId::Back,     VBTN_BACK,  w * 0.5f - 90, T + 40,   55 * 0.55f);
    add(CK_TRIGGER, ControlId::LTrigger, VAXIS_LT,   L + 40,        T + 60,   80 * 0.55f);
    add(CK_TRIGGER, ControlId::RTrigger, VAXIS_RT,   w - R - 130,   T + 60,   80 * 0.55f);

    float dx = L + 250;
    float dy = T + 140;
    float ds = 48;
    add(CK_BUTTON, ControlId::DpadUp,     VBTN_DUP,    dx,      dy - ds, ds * 0.55f);
    add(CK_BUTTON, ControlId::DpadDown,   VBTN_DDOWN,  dx,      dy + ds, ds * 0.55f);
    add(CK_BUTTON, ControlId::DpadLeft,   VBTN_DLEFT,  dx - ds, dy,      ds * 0.55f);
    add(CK_BUTTON, ControlId::DpadRight,  VBTN_DRIGHT, dx + ds, dy,      ds * 0.55f);
    add(CK_TOGGLE, ControlId::DpadToggle, kNoInput,    dx,      33,      50);

    if (tablet) applyTabletLayout(w, h, L, R, B);
}

int controlAt(float px, float py) {
    for (int i = 0; i < s_controlCount; i++) {
        const Control& c = s_controls[i];
        if (isStick(c)) continue;
        if (s_dpadHidden && isDpad(c.controlId)) continue;
        float dx = px - c.cx;
        float dy = py - c.cy;
        if (dx * dx + dy * dy <= c.radius * c.radius) return i;
    }
    int idx = (px < s_screenW * 0.5f) ? s_leftStickIdx : s_rightStickIdx;
    if (idx < 0) return -1;
    if (s_controls[idx].touchId != 0) return -1;
    return idx;
}

void updateStick(int idx, float px, float py) {
    Control& c = s_controls[idx];
    float dx = px - c.cx;
    float dy = py - c.cy;
    float len = sqrtf(dx * dx + dy * dy);
    float nx = dx, ny = dy;
    if (len > c.radius && len > 0.0f) {
        nx = dx / len * c.radius;
        ny = dy / len * c.radius;
    }
    c.thumbX = c.cx + nx;
    c.thumbY = c.cy + ny;
    int ax = (c.kind == CK_STICK) ? VAXIS_LX : VAXIS_RX;
    int ay = (c.kind == CK_STICK) ? VAXIS_LY : VAXIS_RY;
    SDL_SetJoystickVirtualAxis(s_virtualJoy, ax, (Sint16)(nx / c.radius * 32767.0f));
    SDL_SetJoystickVirtualAxis(s_virtualJoy, ay, (Sint16)(ny / c.radius * 32767.0f));
}

void releaseStick(int idx) {
    const Control& c = s_controls[idx];
    int ax = (c.kind == CK_STICK) ? VAXIS_LX : VAXIS_RX;
    int ay = (c.kind == CK_STICK) ? VAXIS_LY : VAXIS_RY;
    SDL_SetJoystickVirtualAxis(s_virtualJoy, ax, 0);
    SDL_SetJoystickVirtualAxis(s_virtualJoy, ay, 0);
}

void releaseAll() {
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

void touchDown(SDL_FingerID touchId, float x, float y) {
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

void touchMove(SDL_FingerID touchId, float x, float y) {
    for (int i = 0; i < s_controlCount; i++) {
        Control& c = s_controls[i];
        if (c.touchId != touchId) continue;
        if (isStick(c)) {
            updateStick(i, x, y);
        }
        return;
    }
}

void touchUp(SDL_FingerID touchId) {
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

void processFinger(Uint32 type, const SDL_TouchFingerEvent& finger) {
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

float targetAlpha(const Control& c) {
    bool pressed = c.touchId != 0;
    if (isStick(c) && !pressed) return 0.0f;
    if (s_dpadHidden && isDpad(c.controlId)) return 0.0f;

    float alpha = lookOf(c.controlId).alpha;
    if (pressed && !isStick(c) && c.kind != CK_TOGGLE) alpha *= 0.45f;
    return alpha;
}

bool approach(float& value, float target, float rate) {
    if (std::abs(target - value) <= 0.005f) {
        value = target;
        return false;
    }
    value += (target - value) * rate;
    return true;
}

struct Item {
    Rect rect;
    float alpha;
    float thumbX, thumbY, thumbRadius;
    std::string_view image;
    std::string_view label;
};

Item itemFor(const Control& c, float alpha) {
    const Look& look = lookOf(c.controlId);
    float w = c.radius * 2;
    float h = w;
    if (c.kind == CK_TOGGLE) {
        w = kToggleWidth * s_scale;
        h = kToggleHeight * s_scale;
    }

    Item item{};
    item.rect = {c.cx - w / 2, c.cy - h / 2, w, h};
    item.alpha = alpha;
    if (isStick(c) && c.touchId != 0) {
        item.thumbX = c.thumbX;
        item.thumbY = c.thumbY;
        item.thumbRadius = c.radius * 0.45f;
    }
    item.image = look.image;
    item.label = look.label;
    return item;
}

} // namespace

void Install(std::span<const Skin> skin) {
    std::lock_guard lock(s_mutex);
    if (s_virtualId != 0) return;
    if (!SDL_WasInit(SDL_INIT_GAMEPAD) && !SDL_InitSubSystem(SDL_INIT_GAMEPAD)) return;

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
    s_lastTouchMs = SDL_GetTicks();
    for (const Skin& entry : skin) {
        lookOf(entry.control) = {std::string(entry.image), std::string(entry.label), entry.alpha, 0.0f};
    }
}

void SetScreen(const Screen& screen) {
    std::lock_guard lock(s_mutex);
    releaseAll();
    s_screenW = screen.width;
    s_screenH = screen.height;
    float k = screen.density / kLayoutDensity * kLayoutScale;
    s_scale = k;
    rebuildLayout(screen.width / k, screen.height / k, screen.safeLeft / k, screen.safeTop / k,
                  screen.safeRight / k, screen.safeBottom / k, screen.height / screen.density > kTabletHeight);
    for (int i = 0; i < s_controlCount; i++) {
        s_controls[i].cx *= k;
        s_controls[i].cy *= k;
        s_controls[i].radius *= k;
    }
}

bool ProcessEvent(void* eventPtr) {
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
        case SDL_EVENT_FINGER_CANCELED: {
            std::lock_guard lock(s_mutex);
            processFinger(event->type, event->tfinger);
            return true;
        }
        default:
            return false;
    }
}

bool Tick() {
    std::lock_guard lock(s_mutex);
    bool pressed = false;
    bool fading = false;
    for (int i = 0; i < s_controlCount; i++) {
        const Control& c = s_controls[i];
        fading |= approach(lookOf(c.controlId).fade, targetAlpha(c), 0.25f);
        pressed |= c.touchId != 0;
    }

    Uint64 now = SDL_GetTicks();
    if (pressed) s_lastTouchMs = now;
    float idle = (now - s_lastTouchMs > kIdleFadeAfterMs) ? kIdleAlpha : 1.0f;
    fading |= approach(s_overlayAlpha, idle, 0.15f);
    return pressed || fading;
}

void Draw(IPainter& painter) {
    std::array<Item, kMaxControls> items;
    int count = 0;

    {
        std::lock_guard lock(s_mutex);
        for (int i = 0; i < s_controlCount; i++) {
            const Control& c = s_controls[i];
            float alpha = lookOf(c.controlId).fade * s_overlayAlpha;
            if (alpha > kMinAlpha) items[count++] = itemFor(c, alpha);
        }
    }

    for (const Item& item : std::span(items).first(count)) {
        if (!item.image.empty()) {
            painter.DrawImage(item.image, item.rect, item.alpha);
        } else if (!item.label.empty()) {
            painter.DrawLabel(item.label, item.rect, item.alpha);
        }
        if (item.thumbRadius > 0.0f) {
            painter.DrawThumb(item.thumbX, item.thumbY, item.thumbRadius, item.alpha * 0.85f);
        }
    }
}

} // namespace rainfall::touch
