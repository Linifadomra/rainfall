#ifndef RAINFALL_TOUCH_OVERLAY_H
#define RAINFALL_TOUCH_OVERLAY_H

#ifdef __cplusplus
extern "C" {
#endif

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

void TouchOverlay_Install(void);
void TouchOverlay_Shutdown(void);
void TouchOverlay_SetVisible(bool visible);
void TouchOverlay_ResetState(void);
void TouchOverlay_SetScreenSize(float w, float h, float safeL, float safeT, float safeR, float safeB);

void TouchOverlay_OnTouchDown(int touchId, float x, float y);
void TouchOverlay_OnTouchMove(int touchId, float x, float y);
void TouchOverlay_OnTouchUp(int touchId);

void TouchOverlay_FeedGyro(float rx, float ry, float dt);

int  TouchOverlay_GetControlCount(void);
void TouchOverlay_GetControlRect(int idx, struct TouchOverlay_ControlRect* out);

#ifdef __cplusplus
}
#endif

#endif
