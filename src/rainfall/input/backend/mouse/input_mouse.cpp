#include <algorithm>
#include <rainfall/input/backend/mouse/input_mouse.h>
#include <cstring>
#if !defined(RAINFALL_SWITCH_BUILD)
#include <SDL3/SDL_mouse.h>
#endif
static interface_mouse_state g_mouse;
static interface_mouse_state g_prevMouse;

static void computeButtonUpdate() {
    g_mouse.pressed = (g_mouse.buttons & ~g_prevMouse.buttons);
    g_mouse.released = (~g_mouse.buttons & g_prevMouse.buttons);
}

void mouseInit() {
    memset(&g_mouse, 0, sizeof(g_mouse));
    memset(&g_prevMouse, 0, sizeof(g_prevMouse));
}

void mouseUpdateStates() {
    computeButtonUpdate();
    g_prevMouse = g_mouse;

    g_mouse.dx = 0.0f;
    g_mouse.dy = 0.0f;
    g_mouse.scrollY = 0.0f;

    g_mouse.buttons &= ~(MOUSE_SCROLL_UP | MOUSE_SCROLL_DOWN);
}

void mouseSetPosition(float x, float y) {
    g_mouse.x = x;
    g_mouse.y = y;
}

void mouseSetDelta(float dx, float dy) {
    g_mouse.dx = dx;
    g_mouse.dy = dy;
}

void mouseSetScroll(float sy) {
    g_mouse.scrollY += sy;

    if (sy > 0)
        g_mouse.buttons |= MOUSE_SCROLL_UP;
    if (sy < 0)
        g_mouse.buttons |= MOUSE_SCROLL_DOWN;
}

mouseButton mapButton(int button) {
    switch (button) {
    case rainfall::input::kMouseButtonLeft:
        return MOUSE_LEFT;
    case rainfall::input::kMouseButtonRight:
        return MOUSE_RIGHT;
    case rainfall::input::kMouseButtonMiddle:
        return MOUSE_MIDDLE;
    default:
        return 0;
    }
}

void mouseSetButtons(mouseButton buttons) {
    g_mouse.buttons = buttons;
}

mouseButton mouseGetButtons() {
    return g_mouse.buttons;
}

const interface_mouse_state* mouseGetState() {
    return &g_mouse;
}

bool mouseGetDown(mouseButton button) {
    return (g_mouse.buttons & button) != 0;
}

bool mouseGetPressed(mouseButton button) {
    return (g_mouse.pressed & button) != 0;
}

bool mouseGetReleased(mouseButton button) {
    return (g_mouse.released & button) != 0;
}

float mouseGetX() {
    return g_mouse.x;
}

float mouseGetY() {
    return g_mouse.y;
}

float mouseGetDeltaX() {
    return g_mouse.dx;
}

float mouseGetDeltaY() {
    return g_mouse.dy;
}

void mouseUpdateTransform(int vx, int vy,
                          int vw, int vh)
{
    MouseTransform t{};

    const float targetW = 640.0f;
    const float targetH = 480.0f;

    const float scale = std::min(
        (float)vw / targetW,
        (float)vh / targetH
    );

    float renderW = targetW * scale;
    float renderH = targetH * scale;

    float padX = (vw - renderW) * 0.5f;
    float padY = (vh - renderH) * 0.5f;

    t.offsetX = (float)vx + padX;
    t.offsetY = (float)vy + padY;

    t.scaleX = targetW / renderW;
    t.scaleY = targetH / renderH;

    g_mouse.mouseTransform = t;
}

void mouseSetTransform(const MouseTransform* transform) {
    if (transform)
        g_mouse.mouseTransform = *transform;
}

void mouseUpdatePosWithTransform(float x, float y)
{
    float vx = g_mouse.mouseTransform.offsetX;
    float vy = g_mouse.mouseTransform.offsetY;

    float sx = g_mouse.mouseTransform.scaleX;
    float sy = g_mouse.mouseTransform.scaleY;

    float newX = ((x - vx) - 32.0f) * sx;
    float newY = ((y - vy) - 32.0f) * sy;

    g_mouse.x = newX;
    g_mouse.y = newY;
}

void mousePollInputs() {
#if defined(RAINFALL_SWITCH_BUILD)
    mouseSetDelta(0.0f, 0.0f);
#else
    float dx,dy;
    SDL_GetRelativeMouseState(&dx,&dy);
    mouseSetDelta(dx, dy);
#endif
}

void rainfall::input::getMouseDelta(float* dx, float* dy) {
    *dx = mouseGetDeltaX();
    *dy = mouseGetDeltaY();
}

void rainfall::input::getMousePosition(float* x, float* y) {
    *x = mouseGetX();
    *y = mouseGetY();
}

bool rainfall::input::isMouseButtonDown(int button) {
    return mouseGetDown(mapButton(button));
}
