#include "rainfall/input/wpad/backend.hpp"
#include "rainfall/input/wpad/wpad.h"
#include "dolphin/mtx.h"
#include "dolphin/pad.h"
#include "revolution/wpad.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

// Attribution: Thanks to Shibbo for the original implementation in Aurora https://github.com/shibbo/aurora

extern "C++" void rainfall_kpad_pointer_to_dpd(s32 chan, f32 px, f32 py, f32* x, f32* y);

namespace {
bool fsFormat(u32 format) {
	return format >= WPAD_FMT_FREESTYLE && format <= WPAD_FMT_FREESTYLE_ACC_DPD;
}

bool clFormat(u32 format) {
	return format >= WPAD_FMT_CLASSIC && format <= WPAD_FMT_CLASSIC_ACC_DPD;
}

bool accFormat(u32 format) {
	return format != WPAD_FMT_CORE && format != WPAD_FMT_FREESTYLE && format != WPAD_FMT_CLASSIC;
}

bool dpdFormat(u32 format) {
	return format == WPAD_FMT_CORE_ACC_DPD || format == WPAD_FMT_FREESTYLE_ACC_DPD ||
		   format == WPAD_FMT_CLASSIC_ACC_DPD || format == WPAD_FMT_CORE_ACC_DPD_FULL;
}

void copyReportImpl(const rainfall::wpad::Channel& channel, void* dest) {
	const auto& sample = channel.sample;

	if (fsFormat(channel.format)) {
		std::memcpy(dest, &sample.fs, sizeof(sample.fs));
	} else if (clFormat(channel.format)) {
		std::memcpy(dest, &sample.cl, sizeof(sample.cl));
	} else if (channel.format == WPAD_FMT_CORE_ACC_DPD_FULL) {
		WPADStatusEx extended{};
		std::memcpy(&extended, &sample.core, sizeof(sample.core));
		std::memcpy(dest, &extended, sizeof(extended));
	} else {
		std::memcpy(dest, &sample.core, sizeof(sample.core));
	}
}

s16 rawAcc(float value) {
	if (!std::isfinite(value)) {
		return 0;
	}

	return static_cast<s16>(std::lround(std::clamp(value * 256.f, -32768.f, 32767.f)));
}

u16 remoteButtons(const PADStatus& pad, bool nunchuk) {
	u16 result = pad.button & (PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT | PAD_BUTTON_DOWN | PAD_BUTTON_UP);
	const std::pair<u32, u16> mapping[] = {{PAD_BUTTON_A, WPAD_BUTTON_A},
										   {PAD_BUTTON_B, WPAD_BUTTON_B},
										   {PAD_BUTTON_X, WPAD_BUTTON_1},
										   {PAD_BUTTON_Y, WPAD_BUTTON_2},
										   {PAD_BUTTON_START, WPAD_BUTTON_PLUS},
										   {PAD_TRIGGER_R, WPAD_BUTTON_MINUS}};

	for (auto [from, to] : mapping) {
		if (pad.button & from) {
			result |= to;
		}
	}

    /*
	if (pad.extButton & PAD_BUTTON_BACK) {
		result |= WPAD_BUTTON_MINUS;
	}

	if (pad.extButton & PAD_BUTTON_GUIDE) {
		result |= WPAD_BUTTON_HOME;
	}*/

	if (nunchuk) {
		if (pad.button & PAD_TRIGGER_Z) {
			result |= WPAD_BUTTON_Z;
		}

		if (pad.button & PAD_TRIGGER_L) {
			result |= WPAD_BUTTON_C;
		}
	}

	return result;
}

u16 classicButtons(const PADStatus& pad) {
	u16 result = 0;
	const std::pair<u32, u16> mapping[] = {
		{PAD_BUTTON_LEFT, WPAD_CL_BUTTON_LEFT},	 {PAD_BUTTON_RIGHT, WPAD_CL_BUTTON_RIGHT},
		{PAD_BUTTON_DOWN, WPAD_CL_BUTTON_DOWN},	 {PAD_BUTTON_UP, WPAD_CL_BUTTON_UP},
		{PAD_BUTTON_A, WPAD_CL_BUTTON_A},		 {PAD_BUTTON_B, WPAD_CL_BUTTON_B},
		{PAD_BUTTON_X, WPAD_CL_BUTTON_X},		 {PAD_BUTTON_Y, WPAD_CL_BUTTON_Y},
		{PAD_BUTTON_START, WPAD_CL_BUTTON_PLUS}, {PAD_TRIGGER_L, WPAD_CL_TRIGGER_L},
		{PAD_TRIGGER_R, WPAD_CL_TRIGGER_R},		 {PAD_TRIGGER_Z, WPAD_CL_TRIGGER_ZR}};

	for (auto [from, to] : mapping) {
		if (pad.button & from) {
			result |= to;
		}
	}

	/*if (pad.extButton & PAD_BUTTON_BACK) {
		result |= WPAD_CL_BUTTON_MINUS;
	}

	if (pad.extButton & PAD_BUTTON_GUIDE) {
		result |= WPAD_CL_BUTTON_HOME;
	}

	if (pad.extButton & PAD_BUTTON_LEFT_STICK) {
		result |= WPAD_CL_TRIGGER_ZL;
	}*/

	return result;
}

void makeSampleImpl(rainfall::wpad::Channel& channel, const rainfall::wpad::HostState& host, double time) {
	auto& sample = channel.sample;
	sample = {};
	sample.format = channel.format;
	sample.time = time;
	auto& core = sample.core;
	const bool connected = channel.connected && !channel.disabled;
	core.dev = WPAD_DEV_NOT_FOUND;
	core.err = WPAD_ERR_NO_CONTROLLER;

	if (connected) {
		core.dev = static_cast<u8>(channel.device);
		core.err = WPAD_ERR_NONE;
	}

	for (auto& object : core.obj) {
		object.traceId = 0xff;
	}

	if (connected) {
		const bool nunchuk = channel.device == WPAD_DEV_FREESTYLE && fsFormat(channel.format);
		Vec accel{0, -1, 0};

		if (!host.blocked) {
			core.button = remoteButtons(host.pad, nunchuk);
			accel = channel.coreAcc.value_or(host.coreAcc);
		}

		if (accFormat(channel.format)) {
			core.accX = rawAcc(-accel.x);
			core.accY = rawAcc(accel.z);
			core.accZ = rawAcc(-accel.y);
		}

		if (channel.dpd && dpdFormat(channel.format) && !host.blocked) {
			sample.pointer = channel.pointer.value_or(host.pointer);
			auto& p = sample.pointer;
			p.isValid =
				p.isValid && std::isfinite(p.x) && std::isfinite(p.y) && std::abs(p.x) <= 1.f && std::abs(p.y) <= 1.f;

			if (p.isValid) {
				f32 midX, midY;
				rainfall_kpad_pointer_to_dpd(static_cast<s32>(&channel - rainfall::wpad::getChannels().data()), p.x, p.y, &midX, &midY);
				constexpr f32 halfSeparation = 50.0f;
				const auto y = static_cast<s16>(std::clamp(midY, 30.0f, 737.0f));
				const auto x = std::clamp(midX, 30.0f + halfSeparation, 993.0f - halfSeparation);
				core.obj[0] = {static_cast<s16>(x - halfSeparation), y, 8, 0};
				core.obj[1] = {static_cast<s16>(x + halfSeparation), y, 8, 1};
			}
		}
	}

	std::memcpy(&sample.fs, &core, sizeof(core));
	std::memcpy(&sample.cl, &core, sizeof(core));

	if (!connected) {
		return;
	}

	if (host.blocked) {
		if (channel.device == WPAD_DEV_FREESTYLE && accFormat(channel.format)) {
			sample.fs.fsAccZ = 256;
		}

		return;
	}

	if (channel.device == WPAD_DEV_FREESTYLE && fsFormat(channel.format)) {
		sample.fs.fsStickX = static_cast<s8>(std::clamp<int>(host.pad.stickX, -127, 127) * 71 / 127);
		sample.fs.fsStickY = static_cast<s8>(std::clamp<int>(host.pad.stickY, -127, 127) * 71 / 127);

		if (accFormat(channel.format)) {
			const auto accel = channel.nunchukAcc.value_or(host.nunchukAcc);
			sample.fs.fsAccX = rawAcc(-accel.x);
			sample.fs.fsAccY = rawAcc(accel.z);
			sample.fs.fsAccZ = rawAcc(-accel.y);
		}
	} else if (channel.device == WPAD_DEV_CLASSIC && clFormat(channel.format)) {
		sample.cl.clButton = classicButtons(host.pad);
		sample.cl.clLStickX = static_cast<s16>(std::clamp<int>(host.pad.stickX, -127, 127) * 308 / 127);
		sample.cl.clLStickY = static_cast<s16>(std::clamp<int>(host.pad.stickY, -127, 127) * 308 / 127);
		sample.cl.clRStickX = static_cast<s16>(std::clamp<int>(host.pad.substickX, -127, 127) * 308 / 127);
		sample.cl.clRStickY = static_cast<s16>(std::clamp<int>(host.pad.substickY, -127, 127) * 308 / 127);
		sample.cl.clTriggerL = static_cast<u8>(host.pad.triggerLeft * 180 / 255);
		sample.cl.clTriggerR = static_cast<u8>(host.pad.triggerRight * 180 / 255);
	}
}
} // namespace

namespace rainfall::wpad {
void makeSample(Channel& channel, const HostState& host, double time) {
	makeSampleImpl(channel, host, time);
}

void copyReport(const Channel& channel, void* dest) {
	copyReportImpl(channel, dest);
}

size_t reportSize(u32 format) {
	if (fsFormat(format)) {
		return sizeof(WPADFSStatus);
	}

	if (clFormat(format)) {
		return sizeof(WPADCLStatus);
	}

	if (format == WPAD_FMT_CORE_ACC_DPD_FULL) {
		return sizeof(WPADStatusEx);
	}

	return sizeof(WPADStatus);
}
} // namespace rainfall::wpad

using namespace rainfall::wpad;

void WPADInit() {
	if (rainfall_wpad_is_init()) {
		return;
	}

	PADInit();
	rainfall_wpad_set_init(true);

	for (auto& channel : rainfall::wpad::getChannels()) {
		channel.sample.core.dev = WPAD_DEV_NOT_FOUND;
		channel.sample.core.err = WPAD_ERR_NO_CONTROLLER;
		std::memcpy(&channel.sample.fs, &channel.sample.core, sizeof(WPADStatus));
		std::memcpy(&channel.sample.cl, &channel.sample.core, sizeof(WPADStatus));
	}

	rainfall::wpad::installHooks(rainfall_wpad_update, rainfall_wpad_shutdown);
}

s32 WPADGetStatus() {
	if (rainfall_wpad_is_init()) {
		return WPAD_STATE_SETUP;
	}

	return WPAD_STATE_DISABLED;
}

s32 WPADProbe(s32 chan, u32* type) {
	const auto status = rainfall::wpad::getResult(chan);

	if (type) {
		*type = WPAD_DEV_NOT_FOUND;

		if (status == WPAD_ERR_NONE) {
			*type = rainfall::wpad::getChannels()[chan].device;
		}
	}

	return status;
}

void WPADRead(s32 chan, void* status) {
	if (!status) {
		return;
	}

	if (!isValid(chan)) {
		WPADStatus empty{};
		empty.dev = WPAD_DEV_NOT_FOUND;
		empty.err = WPAD_ERR_INVALID;
		std::memcpy(status, &empty, sizeof(empty));

		return;
	}

	if (!rainfall_wpad_is_init()) {
		auto empty = rainfall::wpad::getChannels()[chan];
		empty.sample.core = {};
		empty.sample.core.dev = WPAD_DEV_NOT_FOUND;
		empty.sample.core.err = WPAD_ERR_NO_CONTROLLER;
		std::memcpy(&empty.sample.fs, &empty.sample.core, sizeof(WPADStatus));
		std::memcpy(&empty.sample.cl, &empty.sample.core, sizeof(WPADStatus));
		copyReport(empty, status);

		return;
	}

	copyReport(rainfall::wpad::getChannels()[chan], status);
}

u32 WPADGetDataFormat(s32 chan) {
	if (!isValid(chan)) {
		return WPAD_FMT_CORE;
	}

	return rainfall::wpad::getChannels()[chan].format;
}

s32 WPADSetDataFormat(s32 chan, u32 format) {
	if (!isValid(chan) || format > WPAD_FMT_CORE_ACC_DPD_FULL) {
		return WPAD_ERR_INVALID;
	}

	if (const auto status = rainfall::wpad::getResult(chan); status != WPAD_ERR_NONE) {
		return status;
	}

	auto& channel = rainfall::wpad::getChannels()[chan];

	if (channel.format != format) {
		// Buffer stride belongs to the format under which it was registered.
		channel.buffer = nullptr;
		channel.count = channel.index = 0;
		channel.format = format;
	}

	return WPAD_ERR_NONE;
}

void WPADSetAutoSamplingBuf(s32 chan, void* buffer, u32 count) {
	if (!isValid(chan)) {
		return;
	}

	auto& channel = rainfall::wpad::getChannels()[chan];
	channel.buffer = buffer;
	channel.count = 0;

	if (buffer) {
		channel.count = count;
	}

	channel.index = 0;
}

WPADConnectCallback WPADSetConnectCallback(s32 chan, WPADConnectCallback callback) {
	if (!isValid(chan)) {
		return nullptr;
	}

	auto& channel = rainfall::wpad::getChannels()[chan];
	channel.notifyConnect = channel.connected && callback;

	return std::exchange(channel.connect, callback);
}

WPADExtensionCallback WPADSetExtensionCallback(s32 chan, WPADExtensionCallback callback) {
	if (!isValid(chan)) {
		return nullptr;
	}

	auto& channel = rainfall::wpad::getChannels()[chan];
	channel.notifyExtension = channel.connected && callback;

	return std::exchange(channel.extension, callback);
}

WPADSamplingCallback WPADSetSamplingCallback(s32 chan, WPADSamplingCallback callback) {
	if (!isValid(chan)) {
		return nullptr;
	}

	return std::exchange(rainfall::wpad::getChannels()[chan].sampling, callback);
}

void WPADDisconnect(s32 chan) {
	if (!isValid(chan)) {
		return;
	}

	rainfall::wpad::getChannels()[chan].disabled = true;
	PADControlMotor(chan, PAD_MOTOR_STOP);
}

void WPADControlMotor(s32 chan, u32 command) {
	if (isValid(chan) && command <= WPAD_MOTOR_RUMBLE && (command == WPAD_MOTOR_STOP || rainfall::wpad::getResult(chan) == WPAD_ERR_NONE)) {
		PADControlMotor(chan, command);
	}
}

s32 WPADGetInfoAsync(s32 chan, WPADInfo* info, WPADCallback callback) {
	s32 status = WPAD_ERR_INVALID;

	if (info) {
		status = rainfall::wpad::getResult(chan);
	}

	return complete(chan, status, callback, info);
}

void WPADGetAccGravityUnit(s32 chan, u32 type, WPADAcc* acc) {
	if (!acc) {
		return;
	}

	*acc = {};

	if (isValid(chan) && (type == WPAD_DEV_CORE || type == WPAD_DEV_FREESTYLE)) {
		*acc = {256, 256, 256};
	}
}

BOOL WPADIsDpdEnabled(s32 chan) {
	return rainfall::wpad::getResult(chan) == WPAD_ERR_NONE && rainfall::wpad::getChannels()[chan].dpd;
}

s32 WPADControlDpd(s32 chan, u32 command, WPADCallback callback) {
	s32 status = WPAD_ERR_INVALID;

	if (command <= 3) {
		status = rainfall::wpad::getResult(chan);
	}

	if (status == WPAD_ERR_NONE) {
		rainfall::wpad::getChannels()[chan].dpd = command != 0;
	}

	return complete(chan, status, callback);
}

u8 WPADGetDpdSensitivity() {
	return 3;
}

u8 WPADGetSensorBarPosition() {
	return WPAD_SENSOR_BAR_POS_TOP;
}

void WPADSetAutoSleepTime(u8) {
}

void WPADRegisterAllocator(WPADAlloc, WPADFree) {
}

u32 WPADGetWorkMemorySize() {
	return 0;
}

BOOL WPADIsSpeakerEnabled(s32) {
	return FALSE;
}

s32 WPADControlSpeaker(s32 chan, u32, WPADCallback callback) {
	auto status = rainfall::wpad::getResult(chan);

	if (status == WPAD_ERR_NONE) {
		status = WPAD_ERR_INVALID;
	}

	return complete(chan, status, callback);
}

u8 WPADGetSpeakerVolume() {
	return 0;
}

BOOL WPADCanSendStreamData(s32) {
	return FALSE;
}

s32 WPADSendStreamData(s32 chan, void*, u16) {
	auto status = rainfall::wpad::getResult(chan);

	if (status == WPAD_ERR_NONE) {
		return WPAD_ERR_INVALID;
	}

	return status;
}

s32 WPADReadFaceData(s32 chan, void*, u32, u32, WPADCallback callback) {
	if (callback) {
		callback(chan, WPAD_ERR_NONE);
	}

	return WPAD_ERR_NONE;
}
