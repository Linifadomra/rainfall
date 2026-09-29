#include "rainfall/input/wpad/backend.hpp"
#include "rainfall/input/wpad/wpad.h"

#include <algorithm>
#include <chrono>

#include <dolphin/pad.h>

#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/backend/mouse/input_mouse.h"

namespace {
constexpr float kPointerSpeed = 0.05f;
constexpr float kShakeAcc = 2.5f;

struct HostPointer {
	float x = 0.f;
	float y = 0.f;
};

std::array<HostPointer, WPAD_MAX_CONTROLLERS> pointers;
std::array<bool, WPAD_MAX_CONTROLLERS> shakePhase{};

void (*updateHook)() = nullptr;
void (*shutdownHook)() = nullptr;

float stickToUnit(s8 value) {
	return std::clamp(static_cast<float>(value) / 127.f, -1.f, 1.f);
}
} // namespace

namespace rainfall::wpad {
std::array<HostState, WPAD_MAX_CONTROLLERS> readHost() {
	std::array<HostState, WPAD_MAX_CONTROLLERS> hosts{};
	PADStatus pads[PAD_MAX_CONTROLLERS] = {};
	PADRead(pads);

	for (s32 i = 0; i < WPAD_MAX_CONTROLLERS; ++i) {
		auto& host = hosts[i];
		host.pad = pads[i];

		if (host.pad.err != PAD_ERR_NONE) {
			continue;
		}

		if (i == 0) {
			if (rfInputIsMouseButtonDown(RF_MOUSE_BUTTON_LEFT)) {
				host.pad.button |= PAD_BUTTON_A;
			}

			if (rfInputIsMouseButtonDown(RF_MOUSE_BUTTON_RIGHT)) {
				host.pad.button |= PAD_BUTTON_B;
			}
		}

		auto& pointer = pointers[i];
		pointer.x = std::clamp(pointer.x + stickToUnit(host.pad.substickX) * kPointerSpeed, -1.f, 1.f);
		pointer.y = std::clamp(pointer.y - stickToUnit(host.pad.substickY) * kPointerSpeed, -1.f, 1.f);
		host.pointer = {pointer.x, pointer.y, TRUE};

		if (host.pad.button & PAD_BUTTON_Y) {
			shakePhase[i] = !shakePhase[i];
			const float sign = shakePhase[i] ? 1.f : -1.f;
			host.coreAcc = {kShakeAcc * sign, -1.f, kShakeAcc * sign};
			host.nunchukAcc = {kShakeAcc * sign, -1.f, kShakeAcc * sign};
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
