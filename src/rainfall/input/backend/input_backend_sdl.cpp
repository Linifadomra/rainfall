#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/backend/mouse/input_mouse.h"
#include "rainfall/input/backend/gyro/gyro_aim.h"
#include "rainfall/input/backend/touch/touch_overlay.h"
#include "rainfall/input/gamepad.h"
#include "rainfall/input/hooks.h"
#include "rainfall/input/input.hpp"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/log.h"

#include <SDL3/SDL.h>

#include <utility>

namespace rainfall::input {
void noteActiveDevice(Device device);
void noteKeyDown(int scancode);
void noteKeyUp(int scancode);
void noteGamepadConnected(int device, bool connected);
void noteGamepadButton(int device, int button, bool down);
void noteGamepadAxis(int device, int axis, float value);
void noteGamepadBindingButton(int device, int button);
void noteGamepadAxisPoll(int device, int axis, bool positive);
void noteGyro(float x, float y, float z, u64 timestampNs);
void noteAccel(float x, float y, float z);
} // namespace rainfall::input


namespace rainfall::input {
namespace {

SDL_Gamepad* gamepads[rainfall::input::kMaxGamepads] = {};

int findSlotForJoystick(SDL_JoystickID which) {
    for (int i = 0; i < rainfall::input::kMaxGamepads; i++) {
        if (gamepads[i] && SDL_GetJoystickID(SDL_GetGamepadJoystick(gamepads[i])) == which)
            return i;
    }
    return -1;
}

int findFreeSlot() {
    for (int i = 0; i < rainfall::input::kMaxGamepads; i++)
        if (!gamepads[i]) return i;
    return -1;
}

bool isTouchOverlayJoystick(SDL_JoystickID which) {
    const std::uint32_t touchId = rainfall::touchOverlay::getVirtualJoystickId();
    return touchId != 0 && static_cast<std::uint32_t>(which) == touchId;
}

rainfall::input::Device gamepadDeviceFor(SDL_JoystickID which) {
    return isTouchOverlayJoystick(which) ? rainfall::input::Device::Touch : rainfall::input::Device::Gamepad;
}

void enableGamepadGyro(SDL_Gamepad* pad) {
    if (!pad) return;
    if (SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO))
        SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, true);
    if (SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL))
        SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, true);
}

bool gyroUseMouse = false;

struct GamepadOverride {
    Uint16      vendor;
    Uint16      product;
    const char* name;
    const char* body;
};

const GamepadOverride gamepadOverrides[] = {
    { 0x057e, 0x2069, "Nintendo Switch 2 Pro Controller",
      "a:b0,b:b1,back:b14,dpdown:b8,dpleft:b10,dpright:b9,dpup:b11,guide:b16,leftshoulder:b12,"
      "leftstick:b15,lefttrigger:b13,leftx:a0,lefty:a1~,misc1:b17,misc2:b20,paddle1:b18,paddle2:b19,"
      "rightshoulder:b4,rightstick:b7,righttrigger:b5,rightx:a2,righty:a3~,start:b6,x:b2,y:b3," },
};

void applyGamepadOverride(SDL_JoystickID which) {
    Uint16 vendor  = SDL_GetJoystickVendorForID(which);
    Uint16 product = SDL_GetJoystickProductForID(which);

    for (const GamepadOverride& override : gamepadOverrides) {
        if (override.vendor != vendor || override.product != product) continue;

        SDL_GUID guid = SDL_GetJoystickGUIDForID(which);
        char guidStr[64];
        SDL_GUIDToString(guid, guidStr, sizeof(guidStr));

        char mapping[512];
        SDL_snprintf(mapping, sizeof(mapping), "%s,%s,%s", guidStr, override.name, override.body);
        SDL_AddGamepadMapping(mapping);
        return;
    }
}

void openGamepad(SDL_JoystickID which, int preferredSlot = -1) {
    if (findSlotForJoystick(which) >= 0) return; // already open

    int slot = preferredSlot >= 0 ? preferredSlot : findFreeSlot();
    if (slot < 0) return; // all device slots occupied

    applyGamepadOverride(which);

    SDL_Gamepad* pad = SDL_OpenGamepad(which);
    if (!pad) {
        rainfall::logging::debug("input", "SDL_OpenGamepad failed for id %u (%s), will retry", (unsigned)which, SDL_GetError());
        return;
    }

    gamepads[slot] = pad;
    enableGamepadGyro(pad);
    rainfall::input::noteGamepadConnected(slot, true);
    rainfall::logging::debug("input", "gamepad opened in slot %d", slot);
}

void closeGamepad(SDL_JoystickID which) {
    int slot = findSlotForJoystick(which);
    if (slot < 0) return;

    SDL_CloseGamepad(gamepads[slot]);
    gamepads[slot] = nullptr;
    rainfall::input::noteGamepadConnected(slot, false);
}

u64 lastGyroMotionNs = 0;
u64 lastRefreshNs  = 0;

constexpr u64 kRefreshIntervalNs = 1000000000ull;

void mouseMotion(float x, float y, float dx, float dy) {
    rainfall::input::noteActiveDevice(rainfall::input::Device::KeyboardMouse);
    int vx, vy, vw, vh;
    rainfall::renderer::getViewport(&vx, &vy, &vw, &vh);
    mouseUpdateTransform(vx, vy, vw, vh);
    mouseSetDelta(dx, dy);
    mouseUpdatePosWithTransform(x, y);

    if (rainfall::input::mouseIsGyroSource()) {
        u64 nowNs = SDL_GetTicksNS();
        float dt = lastGyroMotionNs > 0 ? (float)(nowNs - lastGyroMotionNs) * 1e-9f : 1.0f / 60.0f;
        lastGyroMotionNs = nowNs;
        if (dt > 0.25f) dt = 0.25f;

        float sens = rainfall::input::getGyroMouseSensitivity();
        rainfall::gyroAim::feedRotationRate(dx * sens, dy * sens, dt, 0.0f, 0.0f, 0.0f);
    }
}

void mouseButtonDown(int button) {
    rainfall::input::noteActiveDevice(rainfall::input::Device::KeyboardMouse);
    mouseButton b = mapButton(button);
    mouseSetButtons(mouseGetButtons() | b);
}

void mouseButtonUp(int button) {
    rainfall::input::noteActiveDevice(rainfall::input::Device::KeyboardMouse);
    mouseButton b = mapButton(button);
    mouseSetButtons(mouseGetButtons() & ~b);
}

void mouseWheel(float y) {
    rainfall::input::noteActiveDevice(rainfall::input::Device::KeyboardMouse);
    mouseSetScroll(y);
}

void keyDown(SDL_Keycode key) {
    rainfall::input::noteActiveDevice(rainfall::input::Device::KeyboardMouse);
    SDL_Scancode sc = SDL_GetScancodeFromKey(key, nullptr);
    rainfall::input::noteKeyDown((int)sc);
}

void keyUp(SDL_Keycode key) {
    rainfall::input::noteActiveDevice(rainfall::input::Device::KeyboardMouse);
    SDL_Scancode sc = SDL_GetScancodeFromKey(key, nullptr);
    rainfall::input::noteKeyUp((int)sc);
}

}
} // namespace rainfall::input

void rainfall::input::setGyroUseMouse(bool enabled) { gyroUseMouse = enabled; }

bool rainfall::input::getPointerOnScreen(float* outX, float* outY) {
    SDL_Window* window = SDL_GetMouseFocus();
    if (window == nullptr) return false;

    float mouseX, mouseY;
    SDL_GetMouseState(&mouseX, &mouseY);

    int windowW, windowH, pixelW, pixelH;
    SDL_GetWindowSize(window, &windowW, &windowH);
    SDL_GetWindowSizeInPixels(window, &pixelW, &pixelH);
    if (windowW <= 0 || windowH <= 0) return false;

    int vx, vy, vw, vh;
    rainfall::renderer::getViewport(&vx, &vy, &vw, &vh);
    if (vw <= 0 || vh <= 0) return false;

    const float px = mouseX * (float)pixelW / (float)windowW;
    const float py = mouseY * (float)pixelH / (float)windowH;
    *outX = (px - (float)vx) / (float)vw * 2.0f - 1.0f;
    *outY = (py - (float)vy) / (float)vh * 2.0f - 1.0f;
    return true;
}

bool rainfall::input::mouseIsGyroSource() {
    return gyroUseMouse && rainfall::gyroAim::isEnabled();
}

bool rainfall::input::gamepadIsConnected(int device) {
    if (device < 0 || device >= rainfall::input::kMaxGamepads) return false;
    return gamepads[device] != nullptr;
}

int rainfall::input::gamepadTouchSlot() {
    const std::uint32_t touchId = rainfall::touchOverlay::getVirtualJoystickId();
    if (touchId == 0) return rainfall::input::kNoGamepadDevice;
    const int slot = findSlotForJoystick(static_cast<SDL_JoystickID>(touchId));
    return slot >= 0 ? slot : rainfall::input::kNoGamepadDevice;
}

const char* rainfall::input::gamepadGetName(int device) {
    if (device < 0 || device >= rainfall::input::kMaxGamepads || !gamepads[device]) return "";
    const char* name = SDL_GetGamepadName(gamepads[device]);
    return name ? name : "";
}

rainfall::input::GamepadType rainfall::input::gamepadGetType(int device) {
    if (device < 0 || device >= rainfall::input::kMaxGamepads || !gamepads[device]) {
        return rainfall::input::GamepadType::Unknown;
    }
    switch (SDL_GetGamepadType(gamepads[device])) {
        case SDL_GAMEPAD_TYPE_STANDARD:                   return rainfall::input::GamepadType::Standard;
        case SDL_GAMEPAD_TYPE_XBOX360:                    return rainfall::input::GamepadType::Xbox360;
        case SDL_GAMEPAD_TYPE_XBOXONE:                    return rainfall::input::GamepadType::XboxOne;
        case SDL_GAMEPAD_TYPE_PS3:                        return rainfall::input::GamepadType::PS3;
        case SDL_GAMEPAD_TYPE_PS4:                        return rainfall::input::GamepadType::PS4;
        case SDL_GAMEPAD_TYPE_PS5:                        return rainfall::input::GamepadType::PS5;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:        return rainfall::input::GamepadType::NintendoSwitchPro;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:  return rainfall::input::GamepadType::NintendoSwitchJoyconLeft;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: return rainfall::input::GamepadType::NintendoSwitchJoyconRight;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:  return rainfall::input::GamepadType::NintendoSwitchJoyconPair;
        case SDL_GAMEPAD_TYPE_GAMECUBE:                   return rainfall::input::GamepadType::GameCube;
        default:                                          return rainfall::input::GamepadType::Unknown;
    }
}

void rainfall::input::gamepadInitAttached() {
    int count = 0;
    SDL_JoystickID* pads = SDL_GetGamepads(&count);
    if (pads) {
        for (int i = 0; i < count && i < rainfall::input::kMaxGamepads; i++) {
            openGamepad(pads[i]);
        }
        SDL_free(pads);
    }
}

void rainfall::input::gamepadRefreshDevices() {
    const u64 nowNs = SDL_GetTicksNS();
    if (nowNs - lastRefreshNs < kRefreshIntervalNs) return;
    lastRefreshNs = nowNs;

    for (int i = 0; i < rainfall::input::kMaxGamepads; i++) {
        if (gamepads[i] && !SDL_GamepadConnected(gamepads[i])) {
            SDL_CloseGamepad(gamepads[i]);
            gamepads[i] = nullptr;
            rainfall::input::noteGamepadConnected(i, false);
        }
    }

    int count = 0;
    SDL_JoystickID* pads = SDL_GetGamepads(&count);
    if (pads) {
        for (int i = 0; i < count; i++) {
            openGamepad(pads[i]);
        }
        SDL_free(pads);
    }
}

void rainfall::input::gamepadRumble(int device, u16 lowFreq, u16 highFreq, u32 durationMs) {
    if (device < 0 || device >= rainfall::input::kMaxGamepads || !gamepads[device]) return;
    SDL_RumbleGamepad(gamepads[device], lowFreq, highFreq, durationMs);
}

void rainfall::input::gamepadStopRumble(int device) {
    if (device < 0 || device >= rainfall::input::kMaxGamepads || !gamepads[device]) return;
    SDL_RumbleGamepad(gamepads[device], 0, 0, 0);
}

void rainfall::input::mouseGyroTick() {
    if (!rainfall::input::mouseIsGyroSource()) return;
    if (lastGyroMotionNs == 0) return;
    u64 nowNs = SDL_GetTicksNS();
    float idleSec = (float)(nowNs - lastGyroMotionNs) * 1e-9f;
    if (idleSec < 0.05f) return;
    rainfall::gyroAim::feedRotationRate(0.0f, 0.0f, idleSec, 0.0f, 0.0f, 0.0f);
    lastGyroMotionNs = nowNs;
}

namespace rainfall::input {

bool swapGamepadSlots(int a, int b) {
    if (a < 0 || a >= kMaxGamepads ||
        b < 0 || b >= kMaxGamepads) return false;
    if (a == b) return true;

    std::swap(gamepads[a], gamepads[b]);

    // reset the per-slot state so held buttons don't carry over
    rainfall::input::noteGamepadConnected(a, false);
    rainfall::input::noteGamepadConnected(b, false);

    rainfall::input::noteGamepadConnected(a, gamepads[a] != nullptr);
    rainfall::input::noteGamepadConnected(b, gamepads[b] != nullptr);
    return true;
}

void assignGamepadToSlot(std::uint32_t joystickId, int slot) {
    if (slot < 0 || slot >= kMaxGamepads) return;

    const SDL_JoystickID which = static_cast<SDL_JoystickID>(joystickId);

    // if the gamepad already has a slot, swap with the target even if the target is empty
    int source = findSlotForJoystick(which);
    if (source == slot) return;
    if (source >= 0) {
        swapGamepadSlots(source, slot);
        rainfall::logging::debug("input", "Swapped controllers in port %d and %d", source, slot);
        return;
    }

    // all slots are full, so replace the controller in the target slot
    if (gamepads[slot]) {
        closeGamepad(SDL_GetGamepadID(gamepads[slot]));
    }
    openGamepad(which, slot);
}

std::uint32_t gamepadIdForSlot(int slot) {
    if (slot < 0 || slot >= kMaxGamepads) return 0;
    if (!gamepads[slot]) return 0;
    return SDL_GetGamepadID(gamepads[slot]);
}

} // namespace rainfall::input

void rainfall::input::processEvent(void* eventPtr) {
    if (!eventPtr) return;
    SDL_Event* event = static_cast<SDL_Event*>(eventPtr);

    switch (event->type) {
        case SDL_EVENT_GAMEPAD_ADDED:
            openGamepad(event->gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            closeGamepad(event->gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
            int slot = findSlotForJoystick(event->gbutton.which);
            if (slot < 0) break;
            rainfall::input::noteActiveDevice(gamepadDeviceFor(event->gbutton.which));
            rainfall::input::noteGamepadButton(slot, event->gbutton.button, true);
            rainfall::input::noteGamepadBindingButton(slot, event->gbutton.button);
            break;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_UP: {
            int slot = findSlotForJoystick(event->gbutton.which);
            if (slot < 0) break;
            rainfall::input::noteActiveDevice(gamepadDeviceFor(event->gbutton.which));
            rainfall::input::noteGamepadButton(slot, event->gbutton.button, false);
            break;
        }
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            int slot = findSlotForJoystick(event->gaxis.which);
            if (slot < 0) break;
            rainfall::input::noteActiveDevice(gamepadDeviceFor(event->gaxis.which));
            rainfall::input::noteGamepadAxis(slot, event->gaxis.axis,
                event->gaxis.value / (float)SDL_JOYSTICK_AXIS_MAX);
            if (event->gaxis.value > 20000 || event->gaxis.value < -20000) {
                rainfall::input::noteGamepadAxisPoll(slot, event->gaxis.axis, event->gaxis.value > 0);
            }
            break;
        }
        case SDL_EVENT_MOUSE_MOTION:
            mouseMotion(event->motion.x, event->motion.y,
                        event->motion.xrel, event->motion.yrel);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            mouseButtonDown(event->button.button);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            mouseButtonUp(event->button.button);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            mouseWheel(event->wheel.y);
            break;
        case SDL_EVENT_KEY_DOWN:
            keyDown(event->key.key);
            break;
        case SDL_EVENT_KEY_UP:
            keyUp(event->key.key);
            break;
        case SDL_EVENT_SENSOR_UPDATE:
            if (event->sensor.which == SDL_SENSOR_GYRO) {
                rainfall::input::noteGyro(event->sensor.data[0], event->sensor.data[1],
                                        event->sensor.data[2], event->sensor.sensor_timestamp);
            } else if (event->gsensor.sensor == SDL_SENSOR_ACCEL) {
                rainfall::input::noteAccel(event->gsensor.data[0], event->gsensor.data[1],
                                        event->gsensor.data[2]);
            }
            break;
        case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
            if (event->gsensor.sensor == SDL_SENSOR_GYRO) {
                rainfall::input::noteGyro(event->gsensor.data[0], event->gsensor.data[1],
                                        event->gsensor.data[2], event->gsensor.sensor_timestamp);
            } else if (event->gsensor.sensor == SDL_SENSOR_ACCEL) {
                rainfall::input::noteAccel(event->gsensor.data[0], event->gsensor.data[1],
                                        event->gsensor.data[2]);
            }
            break;
        default:
            break;
    }
}
