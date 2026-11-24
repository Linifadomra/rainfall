#pragma once

#include <span>
#include <string_view>

namespace rainfall::touch {

enum class ControlId {
    LStick,
    CStick,
    A,
    B,
    X,
    Y,
    Z,
    Start,
    Back,
    LTrigger,
    RTrigger,
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
    DpadToggle,
};

struct Skin {
    ControlId control;
    std::string_view image;
    std::string_view label;
    float alpha;
};

struct Screen {
    float width, height;
    float safeLeft, safeTop, safeRight, safeBottom;
    float density;
};

struct Rect {
    float x, y, w, h;
};

class IPainter {
public:
    virtual ~IPainter() = default;

    virtual void DrawImage(std::string_view image, const Rect& rect, float alpha) = 0;
    virtual void DrawLabel(std::string_view label, const Rect& rect, float alpha) = 0;
    virtual void DrawThumb(float x, float y, float radius, float alpha) = 0;
};

void Install(std::span<const Skin> skin);
void SetScreen(const Screen& screen);
bool ProcessEvent(void* event);

bool Tick();
void Draw(IPainter& painter);

} // namespace rainfall::touch
