#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

#include "wpad.h"
#include <dolphin/pad.h>
#include <dolphin/types.h>
#include <revolution/wpad.h>

namespace rainfall::wpad {
struct HostState {
	PADStatus pad{};
	u16 buttons = 0;
	Vec coreAcc{0, -1, 0};
	Vec nunchukAcc{0, -1, 0};
	RainfallWpadPointer pointer{};
	bool blocked = false;
};

void setHostPointer(s32 chan, float x, float y);

std::array<HostState, WPAD_MAX_CONTROLLERS> readHost();
void installHooks(void (*update)(), void (*shutdown)());
double now();

struct Sample {
	WPADStatus core{};
	WPADFSStatus fs{};
	WPADCLStatus cl{};
	RainfallWpadPointer pointer{};
	double time = 0;
	u32 format = WPAD_FMT_CORE;
};

using Observer = void (*)(s32, const Sample&);
void setObserver(Observer observer, void (*reset)());

struct Channel {
	u32 device = WPAD_DEV_FREESTYLE;
	u32 format = WPAD_FMT_CORE;
	bool connected = false;
	bool disabled = false;
	bool dpd = false;
	bool notifyConnect = false;
	bool notifyExtension = false;
	WPADConnectCallback connect = nullptr;
	WPADExtensionCallback extension = nullptr;
	WPADSamplingCallback sampling = nullptr;
	void* buffer = nullptr;
	u32 count = 0;
	u32 index = 0;
	std::optional<RainfallWpadPointer> pointer;
	std::optional<Vec> coreAcc, nunchukAcc;
	rainfall::wpad::Sample sample{};
};

struct Completion {
	s32 chan;
	WPADCallback callback;
	s32 result;
	WPADInfo* info = nullptr;
};

void makeSample(Channel& channel, const HostState& host, double time);
void copyReport(const Channel& channel, void* dest);
size_t reportSize(u32 format);

WPADInfo getInfo(s32 chan);
bool isValid(s32 chan);
s32 getResult(s32 chan);
s32 complete(s32 chan, s32 status, WPADCallback callback, WPADInfo* info = nullptr);

std::array<Channel, WPAD_MAX_CONTROLLERS>& getChannels();
std::vector<rainfall::wpad::Completion>& getCompletions();
} // namespace rainfall::wpad
