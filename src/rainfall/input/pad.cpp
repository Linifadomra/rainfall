#include "rainfall/input/pad.hpp"
#include "rainfall/input/local_source.hpp"

#include <cstring>

namespace rainfall::pad {
namespace {

int s_maxChannels = 4;
ISource* s_sources[PAD_MAX_CONTROLLERS] = {};

} // anon namespace

void setMaxChannels(int count) {
    s_maxChannels = (count < 0) ? 0 : (count > PAD_MAX_CONTROLLERS ? PAD_MAX_CONTROLLERS : count);
}
int GetMaxChannels() { return s_maxChannels; }

void registerSource(int channel, ISource* source) {
    if (channel < 0 || channel >= PAD_MAX_CONTROLLERS) return;
    s_sources[channel] = source;
}

ISource* getSource(int channel) {
    if (channel < 0 || channel >= PAD_MAX_CONTROLLERS) return nullptr;
    if (s_sources[channel]) return s_sources[channel];
    if (channel == 0) return getLocalSource();
    return nullptr; // unplugged unless a host claims it
}

namespace internal {
ISource* getSource(int channel) {
    return rainfall::pad::getSource(channel);
}
} // namespace internal

void tickAll() {
    for (int i = 0; i < GetMaxChannels(); i++) {
        if (ISource* src = getSource(i)) src->Tick();
    }
}

} // namespace pad
