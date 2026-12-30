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

    bool IsActionHeld(int action) const;

    void SetBindings(rainfall::input::Binding* bindings, int actionCount, int slotCount = rainfall::input::kGcBindingSlots);
    void SetActionPadTable(const rainfall::input::ActionBinding* table, int count);
    void SetDeadzones(float left, float right);
    void SetMouseSensitivity(float sensitivity);
    void SetVirtualNotches(bool enabled);
    void SetVirtualNotchIntensity(float intensity);
    void SetGyroMirror(bool mirror);
    void SetMainStickInvert(bool invertX, bool invertY);
    void SetCStickInvert(bool invertX, bool invertY);

    void SetGamepadDevice(int deviceIndex); // RF_NO_GAMEPAD_DEVICE to disable
    int  GetGamepadDevice() const;
    void SetKeyboardEnabled(bool enabled);

    void LockMouse();
    void UnlockMouse();
    bool IsMouseLocked() const;

    rainfall::InputLocalState m_state;
    rainfall::RumbleState     m_rumble;
};

LocalSource* getLocalSource(int channel);

LocalSource* getLocalSource();

void initLocalSources();

void updateGamepadAssignments();


} // namespace rainfall::pad
