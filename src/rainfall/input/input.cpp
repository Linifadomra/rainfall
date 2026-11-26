#include "rainfall/input/input.hpp"
#include "rainfall/input/backend/gyro/gyro_aim.h"
#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/hooks.h"
#include "rainfall/input/gamepad.h"
#include "rainfall/input/local_source.hpp"
#include "rainfall/input/wpad/backend.hpp"
#include "rainfall/input/wpad/wpad.h"

namespace rainfall::input {

void init() {
    rainfall::input::gamepadInitAttached();
    pad::InitLocalSources();

    pad::UpdateGamepadAssignments();
}

void tick() {
#if !PLATFORM_ANDROID
    static float lastX = 0.0f;
    static float lastY = 0.0f;
    static bool  hasLast = false;

    float x, y;
    if (rainfall::input::getPointerOnScreen(&x, &y)) {
        if (!hasLast || x != lastX || y != lastY) {
            wpad::setHostPointer(0, x, y);
        }
        lastX   = x;
        lastY   = y;
        hasLast = true;
    } else {
        hasLast = false;
    }
#endif

    GyroAim_SetAiming(rainfall::input::activeProfile() == RF_PROFILE_WII);

    pad::TickAll();
    pad::UpdateGamepadAssignments();
    rainfall_wpad_update();
}

bool isKeyHeld(int code) {
    return rainfall::input::keyHeld(code);
}

bool isGamepadButtonHeld(int device, int code) {
    return rainfall::input::gamepadButtonHeld(device, code);
}

int gamepadDeviceCount() {
    return rainfall::input::getGamepadDeviceCount();
}

} // namespace rainfall::input
