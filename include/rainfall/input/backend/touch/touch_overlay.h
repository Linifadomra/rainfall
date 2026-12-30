#ifndef RAINFALL_TOUCH_OVERLAY_H
#define RAINFALL_TOUCH_OVERLAY_H

#include <cstdint>

enum TouchControlId {
    TOUCH_CTRL_LSTICK = 0,
    TOUCH_CTRL_CSTICK,
    TOUCH_CTRL_A,
    TOUCH_CTRL_B,
    TOUCH_CTRL_X,
    TOUCH_CTRL_Y,
    TOUCH_CTRL_Z,
    TOUCH_CTRL_START,
    TOUCH_CTRL_BACK,
    TOUCH_CTRL_LTRIG,
    TOUCH_CTRL_RTRIG,
    TOUCH_CTRL_DPAD_UP,
    TOUCH_CTRL_DPAD_DOWN,
    TOUCH_CTRL_DPAD_LEFT,
    TOUCH_CTRL_DPAD_RIGHT,
};

struct TouchOverlay_ControlRect {
    float x, y, w, h;
    int controlId;
};

namespace rainfall::touchOverlay {

void install();
void shutdown();
void setVisible(bool visible);
void resetState();
void setScreenSize(float w, float h, float safeL, float safeT, float safeR, float safeB);

void onTouchDown(int touchId, float x, float y);
void onTouchMove(int touchId, float x, float y);
void onTouchUp(int touchId);

void feedGyro(float rx, float ry, float dt);

int  getControlCount();
void getControlRect(int idx, struct TouchOverlay_ControlRect* out);
std::uint32_t getVirtualJoystickId();

} // namespace rainfall::touchOverlay

#endif
