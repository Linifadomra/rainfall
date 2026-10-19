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

    bool IsActionHeld(int action) const;

    void SetBindings(RF_InputBinding* bindings, int actionCount, int slotCount = RF_GC_BINDING_SLOTS);
    void SetActionPadTable(const RF_ActionBinding* table, int count);
    void SetDeadzones(float left, float right);
    void SetMouseSensitivity(float sensitivity);
    void SetVirtualNotches(bool enabled);
    void SetVirtualNotchIntensity(float intensity);
    void SetGyroMirror(bool mirror);

    void SetWiiRemoteBindings(bool enabled);

    void SetGamepadDevice(int deviceIndex); // RF_NO_GAMEPAD_DEVICE to disable
    void SetKeyboardEnabled(bool enabled);

    void LockMouse();
    void UnlockMouse();
    bool IsMouseLocked() const;

    RFInputLocalState m_state;
    RFRumbleState     m_rumble;

private:
    RF_InputBinding* m_generalBindings = nullptr;
    int              m_generalActionCount = 0;
    int              m_generalSlotCount = RF_GC_BINDING_SLOTS;
    bool             m_wiiRemoteBindings = false;
};

LocalSource* GetLocalSource(int channel);

LocalSource* GetLocalSource();

void InitLocalSources();

void UpdateGamepadAssignments();


} // namespace rainfall::pad
