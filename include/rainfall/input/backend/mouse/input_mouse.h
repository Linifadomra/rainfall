#ifndef INPUT_MOUSE_H
#define INPUT_MOUSE_H
#include "rainfall/input/backend/input_backend.h"

using mouseButton = unsigned long;

struct MouseTransform {
    float offsetX, offsetY;
    float scaleX, scaleY;
};

struct interface_mouse_state {
    f32 x;
    f32 y;

    f32 dx;
    f32 dy;

    f32 scrollY;

    u32 buttons;

    u32 pressed;
    u32 released;

    MouseTransform mouseTransform;
};

#define MOUSE_LEFT ((mouseButton)1 << 0)
#define MOUSE_RIGHT ((mouseButton)1 << 1)
#define MOUSE_MIDDLE ((mouseButton)1 << 2)

#define MOUSE_X1 ((mouseButton)1 << 3)
#define MOUSE_X2 ((mouseButton)1 << 4)

#define MOUSE_X3 ((mouseButton)1 << 5)
#define MOUSE_X4 ((mouseButton)1 << 6)

#define MOUSE_SCROLL_UP ((mouseButton)1 << 7)
#define MOUSE_SCROLL_DOWN ((mouseButton)1 << 8)
#define MOUSE_SCROLL_LEFT ((mouseButton)1 << 9)
#define MOUSE_SCROLL_RIGHT ((mouseButton)1 << 10)

namespace rainfall::input {
inline constexpr int kMouseButtonLeft = 1;
inline constexpr int kMouseButtonMiddle = 2;
inline constexpr int kMouseButtonRight = 3;
} // namespace rainfall::input

#ifdef __cplusplus
extern "C" {
#endif

const interface_mouse_state* mouseGetState();

void mouseInit();
void mouseUpdateStates();

void mouseSetPosition(float x, float y);
void mouseSetDelta(float dx, float dy);
void mouseSetScroll(float sy);

mouseButton mapButton(int button);
void mouseSetButtons(mouseButton buttons);

mouseButton mouseGetButtons();
bool mouseGetDown(mouseButton button);
bool mouseGetPressed(mouseButton button);
bool mouseGetReleased(mouseButton button);

float mouseGetX();
float mouseGetY();

float mouseGetDeltaX();
float mouseGetDeltaY();

void mouseSetTransform(const MouseTransform* transform);
void mouseUpdateTransform(int vx, int vy, int vw, int vh);
void mouseUpdatePosWithTransform(float x, float y);

void mousePollInputs();

#ifdef __cplusplus
}
#endif

#endif
