#include "rainfall/input/wpad/backend.hpp"
#include "rainfall/input/wpad/wpad.h"

#include <algorithm>
#include <chrono>

#include <dolphin/pad.h>

#include "rainfall/input/backend/gyro/gyro_aim.h"
#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/backend/mouse/input_mouse.h"
#include "rainfall/input/local_source.hpp"

namespace {
constexpr float kPointerSpeed = 0.05f;
constexpr float kShakeAcc = 2.5f;
constexpr int kShakeHalfPeriodFrames = 3;
constexpr float kGyroPointerUnitsPerRadian = 5.f;
constexpr float kGyroReferenceSensitivity = 10.f;
constexpr float kMaxFrameSeconds = 0.1f;

float frameSeconds = 0.f;
double lastHostRead = 0.0;

struct ButtonMapping {
	int action;
	u16 button;
};

constexpr ButtonMapping kWiiButtons[] = {
	{WII_A, WPAD_BUTTON_A},
	{WII_B, WPAD_BUTTON_B},
	{WII_ONE, WPAD_BUTTON_1},
	{WII_TWO, WPAD_BUTTON_2},
	{WII_C, WPAD_BUTTON_C},
	{WII_Z, WPAD_BUTTON_Z},
	{WII_PLUS, WPAD_BUTTON_PLUS},
	{WII_MINUS, WPAD_BUTTON_MINUS},
	{WII_DPAD_UP, WPAD_BUTTON_UP},
	{WII_DPAD_DOWN, WPAD_BUTTON_DOWN},
	{WII_DPAD_LEFT, WPAD_BUTTON_LEFT},
	{WII_DPAD_RIGHT, WPAD_BUTTON_RIGHT},
};

struct HostPointer {
	float x = 0.f;
	float y = 0.f;
};

std::array<HostPointer, WPAD_MAX_CONTROLLERS> pointers;
std::array<int, WPAD_MAX_CONTROLLERS> shakeFrames{};

void (*updateHook)() = nullptr;
void (*shutdownHook)() = nullptr;

float stickToUnit(s8 value) {
	return std::clamp(static_cast<float>(value) / 127.f, -1.f, 1.f);
}

void moveHostPointer(s32 chan, rainfall::wpad::HostState& host, bool center) {
	auto& pointer = pointers[chan];

	if (center) {
		pointer = {};
	} else {
		pointer.x = std::clamp(pointer.x + stickToUnit(host.pad.substickX) * kPointerSpeed, -1.f, 1.f);
		pointer.y = std::clamp(pointer.y - stickToUnit(host.pad.substickY) * kPointerSpeed, -1.f, 1.f);
	}

	float gyroX, gyroY;
	if (chan == 0 && !center && !rfInputMouseIsGyroSource() && GyroAim_GetStickOverride(&gyroX, &gyroY)) {
		const float gain = kGyroPointerUnitsPerRadian * GyroAim_GetSensitivity() / kGyroReferenceSensitivity * frameSeconds;
		pointer.x = std::clamp(pointer.x + gyroX * gain, -1.f, 1.f);
		pointer.y = std::clamp(pointer.y + gyroY * gain, -1.f, 1.f);
	}

	host.pointer = {pointer.x, pointer.y, TRUE};
}

void applyShake(s32 chan, rainfall::wpad::HostState& host, bool shaking) {
	if (!shaking) {
		shakeFrames[chan] = 0;
		return;
	}

	const bool positive = (shakeFrames[chan]++ / kShakeHalfPeriodFrames) % 2 == 0;
	const float sign = positive ? 1.f : -1.f;
	host.coreAcc = {kShakeAcc * sign, -1.f, kShakeAcc * sign};
	host.nunchukAcc = {kShakeAcc * sign, -1.f, kShakeAcc * sign};
}

void mapHost(s32 chan, rainfall::wpad::HostState& host, const rainfall::pad::LocalSource& source) {
	for (const ButtonMapping& mapping : kWiiButtons) {
		if (source.IsActionHeld(mapping.action)) {
			host.buttons |= mapping.button;
		}
	}

	moveHostPointer(chan, host, source.IsActionHeld(WII_POINTER_CENTER));

	const bool shaking = source.IsActionHeld(WII_SHAKE);
	applyShake(chan, host, shaking);

	float rightAccelX, rightAccelY, rightAccelZ;
	if (chan == 0 && !shaking && rfInputGetRightAccelerationG(&rightAccelX, &rightAccelY, &rightAccelZ)) {
		host.coreAcc = {rightAccelX, -rightAccelY, -rightAccelZ};
	}

	float leftAccelX, leftAccelY, leftAccelZ;
	if (chan == 0 && !shaking && rfInputGetLeftAccelerationG(&leftAccelX, &leftAccelY, &leftAccelZ)) {
		host.nunchukAcc = {leftAccelX, -leftAccelY, -leftAccelZ};
	}
}
} // namespace

namespace rainfall::wpad {
void setHostPointer(s32 chan, float x, float y) {
	if (isValid(chan)) {
		pointers[chan] = {std::clamp(x, -1.f, 1.f), std::clamp(y, -1.f, 1.f)};
	}
}

std::array<HostState, WPAD_MAX_CONTROLLERS> readHost() {
	std::array<HostState, WPAD_MAX_CONTROLLERS> hosts{};
	PADStatus pads[PAD_MAX_CONTROLLERS] = {};
	PADRead(pads);

	const double time = now();
	frameSeconds = lastHostRead > 0.0 ? std::min(static_cast<float>(time - lastHostRead), kMaxFrameSeconds) : 0.f;
	lastHostRead = time;

	for (s32 i = 0; i < WPAD_MAX_CONTROLLERS; ++i) {
		auto& host = hosts[i];
		host.pad = pads[i];

		if (host.pad.err != PAD_ERR_NONE) {
			continue;
		}

		const rainfall::pad::LocalSource* source = rainfall::pad::GetLocalSource(i);

		if (source != nullptr) {
			mapHost(i, host, *source);
		}
	}

	return hosts;
}

void installHooks(void (*update)(), void (*shutdown)()) {
	updateHook = update;
	shutdownHook = shutdown;
}

double now() {
	using clock = std::chrono::steady_clock;
	return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}
} // namespace rainfall::wpad
