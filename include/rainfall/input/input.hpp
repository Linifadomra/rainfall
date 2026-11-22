#pragma once
#include "rainfall/input/input.h"

#include <cstdint>

namespace rainfall::input {

void init();
void tick();

bool isBindingHeld(RF_InputBinding binding);

bool  isKeyHeld(int code);
bool  isGamepadButtonHeld(int device, int code);
float gamepadAxisValue(int device, int code);
bool  isGamepadConnected(int device);

int gamepadDeviceCount();

bool isWindowFocused();
void setRelativeMouseMode(bool enabled);
void getMouseDelta(float* dx, float* dy);
void getMousePosition(float* x, float* y);
bool isMouseButtonDown(int button);
void setMouseModeEnabled(bool enabled);
bool isMouseModeEnabled();
bool useMouse();
bool useGyro();

void setGyroUseMouse(bool enabled);
bool mouseIsGyroSource();
void mouseGyroTick();

void processEvent(void* event);

void clearData();

bool pollLastPressedKey(int* outKey);
bool pollLastScancode(int* outScancode);

bool pollLastGamepadButton(int* outDevice, int* outButton);
bool pollLastGamepadAxis(int* outDevice, int* outAxis, bool* outPositive);
bool pollLastGamepadInput(int* outDevice, RF_InputBinding* out);

bool swapGamepadSlots(int a, int b);
void assignGamepadToSlot(std::uint32_t joystickId, int slot);
std::uint32_t gamepadIdForSlot(int slot);

} // namespace rainfall::input
