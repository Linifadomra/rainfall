#include "rainfall/input/local_source.hpp"
#include "rainfall/input/gamepad.h"
#include "rainfall/input/backend/input_backend.h"

namespace rainfall::pad {

LocalSource::LocalSource() {
    rainfall::input::hooksInitState(&m_state);
    rainfall::input::hooksSetActionPadTable(&m_state, kRfDefaultActionPadTable, kRfDefaultActionPadTableCount);
}

bool LocalSource::IsConnected() {
    return rainfall::input::gamepadIsConnected(m_state.gamepadDeviceIndex) || m_state.keyboardEnabled;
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
    rainfall::input::hooksReadState(&pad, &m_state);
    out->button    = pad.button;
    out->stickX    = pad.stickX;    out->stickY    = pad.stickY;
    out->substickX = pad.substickX; out->substickY = pad.substickY;
    out->triggerL  = pad.triggerL;  out->triggerR  = pad.triggerR;
    out->analogA   = pad.analogA;   out->analogB   = pad.analogB;
}

void LocalSource::Reset() {
    rainfall::input::hooksResetState(&m_state); // config/bindings untouched
}

bool LocalSource::IsActionHeld(int action) const {
    return rainfall::input::hooksIsActionHeld(&m_state, action);
}

void LocalSource::SetBindings(input::Binding* bindings, int actionCount, int slotCount) {
    rainfall::input::hooksSetBindingSlots(&m_state, slotCount);
    rainfall::input::hooksSetBindings(&m_state, bindings, actionCount);
}
void LocalSource::SetActionPadTable(const input::ActionBinding* table, int count) {
    rainfall::input::hooksSetActionPadTable(&m_state, table, count);
}
void LocalSource::SetDeadzones(float left, float right) {
    rainfall::input::hooksSetDeadzones(&m_state, left, right);
}
void LocalSource::SetMouseSensitivity(float sensitivity) {
    rainfall::input::hooksSetMouseSensitivity(&m_state, sensitivity);
}
void LocalSource::SetVirtualNotches(bool enabled) {
    rainfall::input::hooksSetVirtualNotches(&m_state, enabled);
}
void LocalSource::SetVirtualNotchIntensity(float intensity) {
    rainfall::input::hooksSetVirtualNotchIntensity(&m_state, intensity);
}
void LocalSource::SetMainStickInvert(bool invertX, bool invertY) {
    rainfall::input::hooksSetMainStickInvert(&m_state, invertX, invertY);
}
void LocalSource::SetCStickInvert(bool invertX, bool invertY) {
    rainfall::input::hooksSetCStickInvert(&m_state, invertX, invertY);
}
void LocalSource::SetGyroMirror(bool mirror) {
    rainfall::input::hooksSetGyroMirror(&m_state, mirror);
}
void LocalSource::SetGamepadDevice(int deviceIndex) {
    rainfall::input::hooksSetGamepadDevice(&m_state, deviceIndex);
}
void LocalSource::SetKeyboardEnabled(bool enabled) {
    rainfall::input::hooksSetKeyboardEnabled(&m_state, enabled);
}
void LocalSource::LockMouse()           { rainfall::input::hooksLockMouse(&m_state); }
void LocalSource::UnlockMouse()         { rainfall::input::hooksUnlockMouse(&m_state); }
bool LocalSource::IsMouseLocked() const { return rainfall::input::hooksIsLockMouse(&m_state); }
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
    if (device == RF_NO_GAMEPAD_DEVICE || !rainfall::input::gamepadIsConnected(device)) return;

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
        if (dev != RF_NO_GAMEPAD_DEVICE && !rainfall::input::gamepadIsConnected(dev)) {
            s_channelDevice[ch] = RF_NO_GAMEPAD_DEVICE;
            GetLocalSource(ch)->SetGamepadDevice(RF_NO_GAMEPAD_DEVICE);
        }
    }

    for (int dev = 0; dev < RF_INPUT_MAX_GAMEPADS; dev++) {
        if (!rainfall::input::gamepadIsConnected(dev)) continue;

        bool claimed = false;
        for (int ch = 0; ch < RF_INPUT_MAX_GAMEPADS; ch++) {
            if (s_channelDevice[ch] == dev) { claimed = true; break; }
        }
        if (claimed) continue;

        for (int ch = 0; ch < RF_INPUT_MAX_GAMEPADS; ch++) {
            if (s_channelDevice[ch] == RF_NO_GAMEPAD_DEVICE) {
                s_channelDevice[ch] = dev;
                GetLocalSource(ch)->SetGamepadDevice(dev);
                break;
            }
        }
    }
}

} // namespace rainfall::pad
