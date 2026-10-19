#include "rainfall/input/local_source.hpp"
#include "rainfall/input/gamepad.h"
#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/action.h"

#include <cstring>

namespace rainfall::pad {

namespace {
constexpr int kButtonSouth = 0;
constexpr int kButtonEast = 1;
constexpr int kButtonWest = 2;
constexpr int kButtonNorth = 3;
constexpr int kButtonBack = 4;
constexpr int kButtonStart = 6;
constexpr int kButtonLeftShoulder = 9;
constexpr int kButtonDpadUp = 11;
constexpr int kButtonDpadDown = 12;
constexpr int kButtonDpadLeft = 13;
constexpr int kButtonDpadRight = 14;
constexpr int kAxisLeftX = 0;
constexpr int kAxisLeftY = 1;
constexpr int kAxisLeftTrigger = 4;

RF_InputBinding* wiiRemoteBindings() {
    static RF_InputBinding table[WII_ACTION_COUNT * RF_WII_BINDING_SLOTS];
    static bool built = false;
    if (!built) {
        for (RF_InputBinding& binding : table) binding = RF_BindingNone();

        struct Entry { int action; RF_InputSourceType type; int code; };
        const Entry entries[] = {
            { WII_A,          RF_SRC_GAMEPAD_BUTTON,   kButtonEast },
            { WII_B,          RF_SRC_GAMEPAD_BUTTON,   kButtonSouth },
            { WII_ONE,        RF_SRC_GAMEPAD_BUTTON,   kButtonWest },
            { WII_TWO,        RF_SRC_GAMEPAD_BUTTON,   kButtonNorth },
            { WII_C,          RF_SRC_GAMEPAD_BUTTON,   kButtonLeftShoulder },
            { WII_Z,          RF_SRC_GAMEPAD_AXIS_POS, kAxisLeftTrigger },
            { WII_PLUS,       RF_SRC_GAMEPAD_BUTTON,   kButtonStart },
            { WII_MINUS,      RF_SRC_GAMEPAD_BUTTON,   kButtonBack },
            { WII_DPAD_UP,    RF_SRC_GAMEPAD_BUTTON,   kButtonDpadUp },
            { WII_DPAD_DOWN,  RF_SRC_GAMEPAD_BUTTON,   kButtonDpadDown },
            { WII_DPAD_LEFT,  RF_SRC_GAMEPAD_BUTTON,   kButtonDpadLeft },
            { WII_DPAD_RIGHT, RF_SRC_GAMEPAD_BUTTON,   kButtonDpadRight },
            { WII_STICK_UP,   RF_SRC_GAMEPAD_AXIS_NEG, kAxisLeftY },
            { WII_STICK_DOWN, RF_SRC_GAMEPAD_AXIS_POS, kAxisLeftY },
            { WII_STICK_LEFT, RF_SRC_GAMEPAD_AXIS_NEG, kAxisLeftX },
            { WII_STICK_RIGHT,RF_SRC_GAMEPAD_AXIS_POS, kAxisLeftX },
        };
        for (const Entry& entry : entries) {
            table[entry.action * RF_WII_BINDING_SLOTS] = { entry.type, entry.code };
        }
        built = true;
    }
    return table;
}

bool isWiiRemoteDevice(int device) {
    const char* name = rfGamepadGetName(device);
    return name != nullptr && std::strstr(name, "Wii Remote") != nullptr;
}
}

LocalSource::LocalSource() {
    rfInputHooks_InitState(&m_state);
    rfInputHooks_SetActionPadTable(&m_state, kRfDefaultActionPadTable, kRfDefaultActionPadTableCount);
}

bool LocalSource::IsConnected() {
    return rfGamepadIsConnected(m_state.gamepadDeviceIndex) || m_state.keyboardEnabled;
}

void LocalSource::SetMotor(u32 command) {
    int device = m_state.gamepadDeviceIndex;
    if (device == RF_NO_GAMEPAD_DEVICE) return;
    if (command == 1)      pcRumbleStart(m_rumble, device);
    else if (command == 2) pcRumbleStopHard(m_rumble, device);
    else if (command == 0) pcRumbleStopSoft(m_rumble, device);
}

void LocalSource::Read(Status* out) {
    PADStatus pad{};
    rfInputHooks_ReadState(&pad, &m_state);
    out->button    = pad.button;
    out->stickX    = pad.stickX;    out->stickY    = pad.stickY;
    out->substickX = pad.substickX; out->substickY = pad.substickY;
    out->triggerL  = pad.triggerL;  out->triggerR  = pad.triggerR;
    out->analogA   = pad.analogA;   out->analogB   = pad.analogB;
}

void LocalSource::Reset() {
    rfInputHooks_ResetState(&m_state); // config/bindings untouched
}

bool LocalSource::IsActionHeld(int action) const {
    return rfInputHooks_IsActionHeld(&m_state, action);
}

void LocalSource::SetBindings(RF_InputBinding* bindings, int actionCount, int slotCount) {
    m_generalBindings = bindings;
    m_generalActionCount = actionCount;
    m_generalSlotCount = slotCount;
    if (m_wiiRemoteBindings) return;
    rfInputHooks_SetBindingSlots(&m_state, slotCount);
    rfInputHooks_SetBindings(&m_state, bindings, actionCount);
}

void LocalSource::SetWiiRemoteBindings(bool enabled) {
    if (enabled == m_wiiRemoteBindings) return;
    m_wiiRemoteBindings = enabled;
    if (enabled) {
        rfInputHooks_SetBindingSlots(&m_state, RF_WII_BINDING_SLOTS);
        rfInputHooks_SetBindings(&m_state, wiiRemoteBindings(), WII_ACTION_COUNT);
    } else if (m_generalBindings) {
        rfInputHooks_SetBindingSlots(&m_state, m_generalSlotCount);
        rfInputHooks_SetBindings(&m_state, m_generalBindings, m_generalActionCount);
    }
}
void LocalSource::SetActionPadTable(const RF_ActionBinding* table, int count) {
    rfInputHooks_SetActionPadTable(&m_state, table, count);
}
void LocalSource::SetDeadzones(float left, float right) {
    rfInputHooks_SetDeadzones(&m_state, left, right);
}
void LocalSource::SetMouseSensitivity(float sensitivity) {
    rfInputHooks_SetMouseSensitivity(&m_state, sensitivity);
}
void LocalSource::SetVirtualNotches(bool enabled) {
    rfInputHooks_SetVirtualNotches(&m_state, enabled);
}
void LocalSource::SetVirtualNotchIntensity(float intensity) {
    rfInputHooks_SetVirtualNotchIntensity(&m_state, intensity);
}
void LocalSource::SetGyroMirror(bool mirror) {
    rfInputHooks_SetGyroMirror(&m_state, mirror);
}
void LocalSource::SetGamepadDevice(int deviceIndex) {
    rfInputHooks_SetGamepadDevice(&m_state, deviceIndex);
}
void LocalSource::SetKeyboardEnabled(bool enabled) {
    rfInputHooks_SetKeyboardEnabled(&m_state, enabled);
}
void LocalSource::LockMouse()           { rfInputHooks_LockMouse(&m_state); }
void LocalSource::UnlockMouse()         { rfInputHooks_UnlockMouse(&m_state); }
bool LocalSource::IsMouseLocked() const { return rfInputHooks_IsLockMouse(&m_state); }
void LocalSource::Tick() { pcRumbleTick(m_rumble, m_state.gamepadDeviceIndex); }

LocalSource* GetLocalSource(int channel) {
    static LocalSource s_local[RF_INPUT_MAX_GAMEPADS];
    if (channel < 0 || channel >= RF_INPUT_MAX_GAMEPADS) return nullptr;
    return &s_local[channel];
}

LocalSource* GetLocalSource() { return GetLocalSource(0); }

}

void pcRumblePreview(float strength) {
    pcRumbleSetStrength(strength);

    rainfall::pad::LocalSource* source = rainfall::pad::GetLocalSource(0);
    const int device = source->m_state.gamepadDeviceIndex;
    if (device == RF_NO_GAMEPAD_DEVICE || !rfGamepadIsConnected(device)) return;

    source->SetMotor(2);
    source->SetMotor(1);
}

namespace rainfall::pad {

void InitLocalSources() {
    SetMaxChannels(RF_INPUT_MAX_GAMEPADS);
    for (int ch = 0; ch < RF_INPUT_MAX_GAMEPADS; ch++) {
        LocalSource* src = GetLocalSource(ch);
        src->SetKeyboardEnabled(ch == 0); // keyboard only ever feeds player 1
        RegisterSource(ch, src);
    }
}

void UpdateGamepadAssignments() {
    static int  s_channelDevice[RF_INPUT_MAX_GAMEPADS];
    static bool s_initialized = false;
    if (!s_initialized) {
        for (int i = 0; i < RF_INPUT_MAX_GAMEPADS; i++) s_channelDevice[i] = RF_NO_GAMEPAD_DEVICE;
        s_initialized = true;
    }

    for (int ch = 0; ch < RF_INPUT_MAX_GAMEPADS; ch++) {
        int dev = s_channelDevice[ch];
        if (dev != RF_NO_GAMEPAD_DEVICE && !rfGamepadIsConnected(dev)) {
            s_channelDevice[ch] = RF_NO_GAMEPAD_DEVICE;
            GetLocalSource(ch)->SetGamepadDevice(RF_NO_GAMEPAD_DEVICE);
            GetLocalSource(ch)->SetWiiRemoteBindings(false);
        }
    }

    for (int dev = 0; dev < RF_INPUT_MAX_GAMEPADS; dev++) {
        if (!rfGamepadIsConnected(dev)) continue;

        bool claimed = false;
        for (int ch = 0; ch < RF_INPUT_MAX_GAMEPADS; ch++) {
            if (s_channelDevice[ch] == dev) { claimed = true; break; }
        }
        if (claimed) continue;

        for (int ch = 0; ch < RF_INPUT_MAX_GAMEPADS; ch++) {
            if (s_channelDevice[ch] == RF_NO_GAMEPAD_DEVICE) {
                s_channelDevice[ch] = dev;
                GetLocalSource(ch)->SetGamepadDevice(dev);
                GetLocalSource(ch)->SetWiiRemoteBindings(isWiiRemoteDevice(dev));
                break;
            }
        }
    }
}

} // namespace rainfall::pad
