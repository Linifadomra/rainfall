#pragma once
#include "rainfall/input/input.h"
#include "rainfall/input/backend/input_backend.h"

#include <cstdint>

namespace rainfall::input {

void init();
void tick();

bool  isKeyHeld(int code);
bool  isGamepadButtonHeld(int device, int code);

int gamepadDeviceCount();

bool swapGamepadSlots(int a, int b);
void assignGamepadToSlot(std::uint32_t joystickId, int slot);
std::uint32_t gamepadIdForSlot(int slot);

} // namespace rainfall::input
