#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "rainfall/input/wpad/wpad.h"
#include "rainfall/input/wpad/backend.hpp"

// Attribution: WPAD implementation based on Aurora

namespace rainfall::wpad {
namespace {
bool initialized = false;
bool updating = false;
rainfall::wpad::Observer observer = nullptr;
void (*resetObserver)() = nullptr;

std::array<rainfall::wpad::Channel, WPAD_MAX_CONTROLLERS> channels;
std::vector<rainfall::wpad::Completion> completions;
}
} // namespace rainfall::wpad
 // namespace

namespace rainfall::wpad {
void setObserver(Observer callback, void (*reset)()) {
	observer = callback;
	resetObserver = reset;
}

bool isValid(s32 chan) {
	return chan >= 0 && chan < WPAD_MAX_CONTROLLERS;
}

std::array<rainfall::wpad::Channel, WPAD_MAX_CONTROLLERS>& getChannels() {
	return channels;
}

std::vector<rainfall::wpad::Completion>& getCompletions() {
	return completions;
}

s32 getResult(s32 chan) {
	if (!rainfall::wpad::isValid(chan)) {
		return WPAD_ERR_INVALID;
	}

	if (rainfall::wpad::isInit() && rainfall::wpad::getChannels()[chan].connected && !rainfall::wpad::getChannels()[chan].disabled) {
		return WPAD_ERR_NONE;
	}

	return WPAD_ERR_NO_CONTROLLER;
}

s32 complete(s32 chan, s32 status, WPADCallback callback, WPADInfo* info) {
	if (callback || info) {
		completions.push_back({chan, callback, status, info});
	}

	return status;
}

WPADInfo getInfo(s32 chan) {
	/*
	float percent = -1;
	const auto power = PADGetBatteryState(chan, &percent);*/
	WPADInfo info{};
	const auto& channel = rainfall::wpad::getChannels()[chan];
	info.dpd = channel.dpd;
	info.attach = channel.device != WPAD_DEV_CORE;
	info.battery = WPAD_BATTERY_LEVEL_MAX;

	/*
	if (power == PAD_BATTERYSTATE_ON_BATTERY && std::isfinite(percent) && percent >= 0) {
		info.battery = static_cast<u8>(std::clamp(static_cast<int>(std::ceil(percent * 4)), 0, 4));
		info.lowBat = info.battery <= WPAD_BATTERY_LEVEL_LOW;
		info.nearempty = info.battery == WPAD_BATTERY_LEVEL_CRITICAL;
	}

	info.led = static_cast<u8>(1u << chan);*/

	// TODO: better led support?
	info.battery = 100;
	info.lowBat = false;
	info.nearempty = false;
	info.led = 0;

	return info;
}

} // namespace rainfall::wpad

void rainfall::wpad::update() {
	if (!initialized || updating) {
		return;
	}

	updating = true;
	// Requests made by callbacks are completed on the next update.
	auto pending = std::exchange(completions, {});
	const auto host = rainfall::wpad::readHost();
	const double time = rainfall::wpad::now();

	for (s32 i = 0; i < WPAD_MAX_CONTROLLERS && initialized; ++i) {
		auto& channel = channels[i];
		const bool present = host[i].pad.err == PAD_ERR_NONE;

		if (!present) {
			channel.disabled = false;
		}

		const bool connected = present && !channel.disabled;
		const bool changed = connected != channel.connected;
		const bool extensionChanged = std::exchange(channel.notifyExtension, false);
		const bool notifyConnect = std::exchange(channel.notifyConnect, false);
		channel.connected = connected;

		if (observer && connected && (changed || extensionChanged)) {
			WPADSetDataFormat(i, channel.device * 3 + 2);
			channel.dpd = true;
		}

		rainfall::wpad::makeSample(channel, host[i], time);

		if (changed && !connected) {
			PADControlMotor(i, PAD_MOTOR_STOP);
		}

		if ((changed || notifyConnect) && channel.connect) {
			s32 reason = WPAD_ERR_NO_CONTROLLER;

			if (connected) {
				reason = WPAD_ERR_NONE;
			}

			channel.connect(i, reason);
		}

		if (!initialized) {
			break;
		}

		if (connected && (changed || extensionChanged || channel.notifyExtension) && channel.extension &&
			!channel.disabled) {
			channel.notifyExtension = false;
			channel.extension(i, channel.device);
		}

		if (!initialized) {
			break;
		}

		// Callbacks can change the format or disconnect the channel.
		rainfall::wpad::makeSample(channel, host[i], time);

		if (channel.connected || changed) {
			if (channel.buffer && channel.count) {
				rainfall::wpad::copyReport(channel, static_cast<u8*>(channel.buffer) + channel.index * rainfall::wpad::reportSize(channel.format));
				channel.index = (channel.index + 1) % channel.count;
			}

			if (observer) {
				observer(i, channel.sample);
			}

			if (channel.sampling) {
				channel.sampling(i);
			}
		}
	}

	for (auto& completion : pending) {
		if (!initialized) {
			break;
		}

		auto status = completion.result;

		if (status == WPAD_ERR_NONE) {
			status = rainfall::wpad::getResult(completion.chan);
		}

		if (status == WPAD_ERR_NONE && completion.info) {
			*completion.info = rainfall::wpad::getInfo(completion.chan);
		}

		if (completion.callback) {
			completion.callback(completion.chan, status);
		}
	}

	updating = false;
}

void rainfall::wpad::shutdown() {
	if (!initialized) {
		return;
	}

	for (s32 i = 0; i < WPAD_MAX_CONTROLLERS; ++i) {
		PADControlMotor(i, PAD_MOTOR_STOP);
	}

	initialized = false;
	channels = {};
	completions.clear();

	if (resetObserver) {
		resetObserver();
	}

	observer = nullptr;
	resetObserver = nullptr;
	rainfall::wpad::installHooks(nullptr, nullptr);
}

void rainfall::wpad::reconnect(s32 chan) {
	if (rainfall::wpad::isValid(chan)) {
		channels[chan].disabled = false;
	}
}

BOOL rainfall::wpad::setDevice(s32 chan, u32 device) {
	if (!rainfall::wpad::isValid(chan) || device > WPAD_DEV_CLASSIC) {
		return FALSE;
	}

	auto& channel = channels[chan];

	if (channel.device != device) {
		channel.device = device;
		channel.notifyExtension = true;
	}

	return TRUE;
}

void rainfall::wpad::setPointer(s32 chan, const RainfallWpadPointer* pointer) {
	if (!rainfall::wpad::isValid(chan)) {
		return;
	}

	if (pointer) {
		channels[chan].pointer = *pointer;
	} else {
		channels[chan].pointer.reset();
	}
}

void rainfall::wpad::setAcceleration(s32 chan, const Vec* core, const Vec* nunchuk) {
	if (!rainfall::wpad::isValid(chan)) {
		return;
	}

	if (core) {
		channels[chan].coreAcc = *core;
	} else {
		channels[chan].coreAcc.reset();
	}

	if (nunchuk) {
		channels[chan].nunchukAcc = *nunchuk;
	} else {
		channels[chan].nunchukAcc.reset();
	}
}

BOOL rainfall::wpad::isInit() {
	return initialized;
}

void rainfall::wpad::setInit(BOOL isInit) {
	initialized = isInit;
}

void rainfall::wpad::setUpdating(BOOL isUpdating) {
	updating = isUpdating;
}
