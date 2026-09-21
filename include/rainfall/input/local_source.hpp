#pragma once
#include "rainfall/input/gamepad.h"
#include "rainfall/input/hooks.h"
#include "rainfall/input/pad.hpp"
#include "rainfall/input/rumble.h"

namespace rainfall::pad {

class LocalSource : public ISource {
public:
    LocalSource();

    bool IsConnected() override;
    void Read(Status* out) override;
    void Reset() override;
    void SetMotor(u32 command) override;
    void Tick() override; 

    void SetBindings(RF_InputBinding* bindings, int actionCount);
    void SetActionPadTable(const RF_ActionBinding* table, int count);
    void SetDeadzones(float left, float right);
    void SetMouseSensitivity(float sensitivity);
    void SetVirtualNotches(bool enabled);
    void SetGyroMirror(bool mirror);

    void SetGamepadDevice(int deviceIndex); // RF_NO_GAMEPAD_DEVICE to disable
    void SetKeyboardEnabled(bool enabled);

    void LockMouse();
    void UnlockMouse();
    bool IsMouseLocked() const;

    RFInputLocalState m_state;
    RFRumbleState     m_rumble;
};

LocalSource* GetLocalSource(int channel);

LocalSource* GetLocalSource();

void InitLocalSources();

void UpdateGamepadAssignments();


} // namespace rainfall::pad
