#include "rainfall/input/backend/gyro/gyro_aim.h"
#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/backend/mouse/input_mouse.h"
#include "rainfall/input/gamepad.h"
#include "rainfall/input/hooks.h"
#include "rainfall/log.h"
#include "rainfall/render/rf/renderer.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cstring>

extern "C" void rfInputBackend_NoteActiveDevice(RF_InputDevice device);
extern "C" void rfInputBackend_NoteKeyDown(int scancode);
extern "C" void rfInputBackend_NoteKeyUp(int scancode);
extern "C" void rfInputBackend_NoteGamepadConnected(int device, bool connected);
extern "C" void rfInputBackend_NoteGamepadButton(int device, int button, bool down);
extern "C" void rfInputBackend_NoteGamepadAxis(int device, int axis, float value);
extern "C" void rfInputBackend_NoteGamepadBindingButton(int device, int button);
extern "C" void rfInputBackend_NoteGamepadAxisPoll(int device, int axis, bool positive);
extern "C" void rfInputBackend_NoteGyro(float x, float y, float z, u64 timestampNs);
extern "C" void rfInputBackend_NoteLeftAccel(float x, float y, float z);
extern "C" void rfInputBackend_NoteRightAccel(float x, float y, float z);
extern "C" void rfInputBackend_NoteAccelFromWiiRemote(bool fromWiiRemote);

namespace {

    SDL_Gamepad* gamepads[RF_INPUT_MAX_GAMEPADS] = {};

    int findSlotForJoystick(SDL_JoystickID which) {
        for (int i = 0; i < RF_INPUT_MAX_GAMEPADS; i++) {
            if (gamepads[i] && SDL_GetJoystickID(SDL_GetGamepadJoystick(gamepads[i])) == which)
                return i;
        }
        return -1;
    }

    int findFreeSlot() {
        for (int i = 0; i < RF_INPUT_MAX_GAMEPADS; i++)
            if (!gamepads[i]) return i;
        return -1;
    }

    RF_InputDevice gamepadDeviceFor(SDL_JoystickID which) {
        return SDL_IsJoystickVirtual(which) ? RF_INPUT_DEVICE_TOUCH : RF_INPUT_DEVICE_GAMEPAD;
    }

    void enableGamepadGyro(SDL_Gamepad* pad) {
        if (!pad) return;
        if (SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO))
            SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, true);
        if (SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL))
            SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, true);
        if (SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL_L))
            SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL_L, true);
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

    void openGamepad(SDL_JoystickID which) {
        if (findSlotForJoystick(which) >= 0) return; // already open

        int slot = 0;
        if (slot < 0) return; // all device slots occupied

        applyGamepadOverride(which);

        SDL_Gamepad* pad = SDL_OpenGamepad(which);
        RF_DEBUG("input", "gamepad %s opened", SDL_GetGamepadName(pad));
        SDL_SetGamepadPlayerIndex(pad, 0);
        if (!pad) return;

        gamepads[slot] = pad;
        enableGamepadGyro(pad);
        rfInputBackend_NoteGamepadConnected(slot, true);
        RF_DEBUG("input", "gamepad opened in slot %d", slot);
    }

    void closeGamepad(SDL_JoystickID which) {
        int slot = findSlotForJoystick(which);
        if (slot < 0) return;

        SDL_CloseGamepad(gamepads[slot]);
        gamepads[slot] = nullptr;
        rfInputBackend_NoteGamepadConnected(slot, false);
    }

    u64 lastGyroMotionNs = 0;

    constexpr float kWiiIrWidth = 1023.0f;
    constexpr float kWiiIrHeight = 767.0f;
    constexpr u64 kWiiIrStaleNs = 500000000;

    float wiiIrX = 0.0f;
    float wiiIrY = 0.0f;
    u64 wiiIrLastNs = 0;

    bool isWiiRemotePointer(SDL_MouseID which) {
        const char* name = SDL_GetMouseNameForID(which);
        return name != nullptr && SDL_strstr(name, "Nintendo Wii Remote") != nullptr;
    }

    bool isWiiRemoteJoystick(SDL_JoystickID which) {
        const char* name = SDL_GetJoystickNameForID(which);
        return name != nullptr && SDL_strstr(name, "Wii Remote") != nullptr;
    }

    void mouseMotion(float x, float y, float dx, float dy) {
        rfInputBackend_NoteActiveDevice(RF_INPUT_DEVICE_KEYBOARD_MOUSE);
        int vx, vy, vw, vh;
        rfRendererGetViewport(&vx, &vy, &vw, &vh);
        mouseUpdateTransform(vx, vy, vw, vh);
        mouseSetDelta(dx, dy);
        mouseUpdatePosWithTransform(x, y);

        if (rfInputMouseIsGyroSource()) {
            u64 nowNs = SDL_GetTicksNS();
            float dt = lastGyroMotionNs > 0 ? (float)(nowNs - lastGyroMotionNs) * 1e-9f : 1.0f / 60.0f;
            lastGyroMotionNs = nowNs;
            if (dt > 0.25f) dt = 0.25f;

            float sens = rfInput_GetGyroMouseSensitivity();
            GyroAim_FeedRotationRate(dx * sens, dy * sens, dt, 0.0f, 0.0f, 0.0f);
        }
    }

    void mouseButtonDown(int button) {
        rfInputBackend_NoteActiveDevice(RF_INPUT_DEVICE_KEYBOARD_MOUSE);
        mouseButton b = mapButton(button);
        mouseSetButtons(mouseGetButtons() | b);
    }

    void mouseButtonUp(int button) {
        rfInputBackend_NoteActiveDevice(RF_INPUT_DEVICE_KEYBOARD_MOUSE);
        mouseButton b = mapButton(button);
        mouseSetButtons(mouseGetButtons() & ~b);
    }

    void mouseWheel(float y) {
        rfInputBackend_NoteActiveDevice(RF_INPUT_DEVICE_KEYBOARD_MOUSE);
        mouseSetScroll(y);
    }

    void keyDown(SDL_Keycode key) {
        rfInputBackend_NoteActiveDevice(RF_INPUT_DEVICE_KEYBOARD_MOUSE);
        SDL_Scancode sc = SDL_GetScancodeFromKey(key, NULL);
        rfInputBackend_NoteKeyDown((int)sc);
    }

    void keyUp(SDL_Keycode key) {
        rfInputBackend_NoteActiveDevice(RF_INPUT_DEVICE_KEYBOARD_MOUSE);
        SDL_Scancode sc = SDL_GetScancodeFromKey(key, NULL);
        rfInputBackend_NoteKeyUp((int)sc);
    }

} // namespace

extern "C" void rfInput_SetGyroUseMouse(bool enabled) { gyroUseMouse = enabled; }

extern "C" bool rfInputGetWiiPointer(float* outX, float* outY) {
    if (wiiIrLastNs == 0 || SDL_GetTicksNS() - wiiIrLastNs > kWiiIrStaleNs) return false;
    *outX = wiiIrX * 2.0f - 1.0f;
    *outY = wiiIrY * 2.0f - 1.0f;
    return true;
}

extern "C" bool rfInputGetPointerOnScreen(float* outX, float* outY) {
    SDL_Window* window = SDL_GetMouseFocus();
    if (window == nullptr) return false;

    float mouseX, mouseY;
    SDL_GetMouseState(&mouseX, &mouseY);

    int windowW, windowH, pixelW, pixelH;
    SDL_GetWindowSize(window, &windowW, &windowH);
    SDL_GetWindowSizeInPixels(window, &pixelW, &pixelH);
    if (windowW <= 0 || windowH <= 0) return false;

    int vx, vy, vw, vh;
    rfRendererGetViewport(&vx, &vy, &vw, &vh);
    if (vw <= 0 || vh <= 0) return false;

    const float px = mouseX * (float)pixelW / (float)windowW;
    const float py = mouseY * (float)pixelH / (float)windowH;
    *outX = (px - (float)vx) / (float)vw * 2.0f - 1.0f;
    *outY = (py - (float)vy) / (float)vh * 2.0f - 1.0f;
    return true;
}

extern "C" bool rfInputMouseIsGyroSource(void) {
    return gyroUseMouse && GyroAim_IsEnabled();
}

extern "C" bool rfGamepadIsConnected(int device) {
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS) return false;
    return gamepads[device] != nullptr;
}

extern "C" const char* rfGamepadGetName(int device) {
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS || !gamepads[device]) return "";
    const char* name = SDL_GetGamepadName(gamepads[device]);
    return name ? name : "";
}

extern "C" void rfGamepadInitAttached(void) {
    int count = 0;
    SDL_JoystickID* pads = SDL_GetGamepads(&count);
    if (pads) {
        for (int i = 0; i < count && i < RF_INPUT_MAX_GAMEPADS; i++) {
            openGamepad(pads[i]);
        }
        SDL_free(pads);
    }
}

extern "C" void rfGamepadRumble(int device, u16 lowFreq, u16 highFreq, u32 durationMs) {
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS || !gamepads[device]) return;
    SDL_RumbleGamepad(gamepads[device], lowFreq, highFreq, durationMs);
}

extern "C" void rfGamepadStopRumble(int device) {
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS || !gamepads[device]) return;
    SDL_RumbleGamepad(gamepads[device], 0, 0, 0);
}

extern "C" bool rfGamepadCanSendStreamData(int device) {
    RF_INFO("input_sdl", "rfGamepadCanSendStreamData");
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS || !gamepads[device]) return false;
    if (strstr(SDL_GetGamepadName(gamepads[device]), "Nintendo Wii Remote")) {
        return true;
    } else return false;
}

extern "C" void rfGamepadSendStreamData(int device, void* data, int size) {
    RF_INFO("input_sdl", "rfGamepadSendStreamData 1");
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS || !gamepads[device]) return;
    RF_INFO("input_sdl", "rfGamepadSendStreamData 2");
    if (strstr(SDL_GetGamepadName(gamepads[device]), "Nintendo Wii Remote")) {
        RF_INFO("input_sdl", "rfGamepadSendStreamData 3");
        SDL_SendGamepadEffect(gamepads[device], data, size);
    }
}

extern "C" void rfInputMouseGyroTick(void) {
    if (!rfInputMouseIsGyroSource()) return;
    if (lastGyroMotionNs == 0) return;
    u64 nowNs = SDL_GetTicksNS();
    float idleSec = (float)(nowNs - lastGyroMotionNs) * 1e-9f;
    if (idleSec < 0.05f) return;
    GyroAim_FeedRotationRate(0.0f, 0.0f, idleSec, 0.0f, 0.0f, 0.0f);
    lastGyroMotionNs = nowNs;
}

void rfInputProcessEvent(void* eventPtr) {
    if (!eventPtr) return;
    SDL_Event* event = static_cast< SDL_Event* >(eventPtr);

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
        rfInputBackend_NoteActiveDevice(gamepadDeviceFor(event->gbutton.which));
        rfInputBackend_NoteGamepadButton(slot, event->gbutton.button, true);
        rfInputBackend_NoteGamepadBindingButton(slot, event->gbutton.button);
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        int slot = findSlotForJoystick(event->gbutton.which);
        if (slot < 0) break;
        rfInputBackend_NoteActiveDevice(gamepadDeviceFor(event->gbutton.which));
        rfInputBackend_NoteGamepadButton(slot, event->gbutton.button, false);
        break;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        int slot = findSlotForJoystick(event->gaxis.which);
        if (slot < 0) break;
        rfInputBackend_NoteActiveDevice(gamepadDeviceFor(event->gaxis.which));
        rfInputBackend_NoteGamepadAxis(slot, event->gaxis.axis, 
            event->gaxis.value / (float)SDL_JOYSTICK_AXIS_MAX);
        if (event->gaxis.value > 20000 || event->gaxis.value < -20000) {
            rfInputBackend_NoteGamepadAxisPoll(slot, event->gaxis.axis, event->gaxis.value > 0);
        }
        break;
    }
    case SDL_EVENT_MOUSE_MOTION:
        if (isWiiRemotePointer(event->motion.which)) {
            wiiIrX = std::clamp(wiiIrX + event->motion.xrel / kWiiIrWidth, 0.0f, 1.0f);
            wiiIrY = std::clamp(wiiIrY + event->motion.yrel / kWiiIrHeight, 0.0f, 1.0f);
            wiiIrLastNs = SDL_GetTicksNS();
            break;
        }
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
            rfInputBackend_NoteGyro(event->sensor.data[0], event->sensor.data[1], 
                event->sensor.data[2], event->sensor.sensor_timestamp);
        } else if (event->gsensor.sensor == SDL_SENSOR_ACCEL || event->gsensor.sensor == SDL_SENSOR_ACCEL_R) {
            rfInputBackend_NoteAccelFromWiiRemote(isWiiRemoteJoystick(event->gsensor.which));
            rfInputBackend_NoteRightAccel(event->gsensor.data[0], event->gsensor.data[1], 
                event->gsensor.data[2]);
        } else if (event->gsensor.sensor == SDL_SENSOR_ACCEL_L) {
            rfInputBackend_NoteLeftAccel(event->gsensor.data[0], event->gsensor.data[1], 
                event->gsensor.data[2]);
        }
        break;
    case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
        if (event->gsensor.sensor == SDL_SENSOR_GYRO) {
            if (isWiiRemoteJoystick(event->gsensor.which)) break;
            rfInputBackend_NoteGyro(event->gsensor.data[0], event->gsensor.data[1], 
                event->gsensor.data[2], event->gsensor.sensor_timestamp);
        } else if (event->gsensor.sensor == SDL_SENSOR_ACCEL_L) {
            rfInputBackend_NoteLeftAccel(event->gsensor.data[0], event->gsensor.data[1],
                 event->gsensor.data[2]);
        } else if (event->gsensor.sensor == SDL_SENSOR_ACCEL || event->gsensor.sensor == SDL_SENSOR_ACCEL_R) {
            rfInputBackend_NoteAccelFromWiiRemote(isWiiRemoteJoystick(event->gsensor.which));
            rfInputBackend_NoteRightAccel(event->gsensor.data[0], event->gsensor.data[1],
                 event->gsensor.data[2]);
        }
        break;
    default:
        break;
    }
}
