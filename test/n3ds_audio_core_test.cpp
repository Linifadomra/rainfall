#include "rainfall/audio/n3ds/audio_core.h"

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>

using namespace rainfall::n3ds;

namespace {

void testQueue() {
    AudioBlockQueue queue;
    std::array<int16_t, kAudioBlockSamples> block{};
    std::array<int16_t, kAudioBlockSamples> out{};
    block[0] = 1234;
    block[1] = -4321;

    assert(!queue.push(nullptr, 1));
    assert(queue.pop(out.data(), kAudioBlockFrames) == AudioPopResult::Silence);
    assert(out[0] == 0 && out[1] == 0);
    assert(queue.push(block.data(), 2));
    assert(queue.pop(out.data(), 2) == AudioPopResult::Data);
    assert(out[0] == 1234 && out[1] == -4321);
    assert(out[2] == 0 && out[3] == 0);

    for (uint32_t i = 0; i < kAudioQueueBlocks; i++) {
        assert(queue.push(block.data(), 1));
    }
    assert(!queue.push(block.data(), 1));
    assert(queue.discard() == kAudioQueueBlocks);
    const RFN3DSAudioStats stats = queue.stats(1, 2, 3, 4, 5, 6, 7);
    assert(stats.queueDepth == 0);
    assert(stats.underruns == 1);
    assert(stats.overruns == 1);
    assert(stats.ndspDryPasses == 6);
    assert(stats.ndspFreeMax == 7);
}

void testVoices() {
    PcmVoiceBank voices;
    const int16_t mono[] = {1000, -1000};
    assert(voices.submit(nullptr, 1, 1, 1.0f, false) == PcmVoiceBank::kInvalidVoice);
    assert(voices.submit(mono, 1, 3, 1.0f, false) == PcmVoiceBank::kInvalidVoice);
    assert(voices.submit(mono, 1, 1, std::numeric_limits<float>::quiet_NaN(), false) ==
           PcmVoiceBank::kInvalidVoice);

    const int handle = voices.submit(mono, 2, 1, 1.0f, false);
    assert(handle >= 0);
    assert(voices.setPan(handle, 0.0f));
    std::array<int16_t, 4> output{};
    voices.mix(output.data(), 2);
    assert(output[0] == 1000 && output[1] == 0);
    assert(output[2] == -1000 && output[3] == 0);
    assert(!voices.isPlaying(handle));
    assert(voices.reap() == 1);
    assert(voices.liveBuffers() == 0);

    for (uint32_t i = 0; i < kPcmVoiceCount; i++) {
        assert(voices.submit(mono, 1, 1, 1.0f, true) >= 0);
    }
    assert(voices.submit(mono, 1, 1, 1.0f, true) == PcmVoiceBank::kInvalidVoice);
    voices.stopAll();
    voices.mix(output.data(), 1);
    assert(voices.reap() == kPcmVoiceCount);
}

struct DeviceState {
    uint32_t acquires = 0;
    uint32_t starts = 0;
    uint32_t stops = 0;
    uint32_t pauses = 0;
    uint32_t primes = 0;
    uint32_t releases = 0;
};

uint32_t acquire(void* ctx) {
    static_cast<DeviceState*>(ctx)->acquires++;
    return RF_N3DS_AUDIO_ERROR_NONE;
}

bool start(void* ctx) {
    static_cast<DeviceState*>(ctx)->starts++;
    return true;
}

void stop(void* ctx) { static_cast<DeviceState*>(ctx)->stops++; }

void pause(void* ctx, bool) { static_cast<DeviceState*>(ctx)->pauses++; }

void prime(void* ctx) { static_cast<DeviceState*>(ctx)->primes++; }

void release(void* ctx) { static_cast<DeviceState*>(ctx)->releases++; }

void testLifecycle() {
    AudioBlockQueue queue;
    AudioLifecycle failed;
    failed.bind({}, &queue);
    assert(!failed.init());
    assert(failed.status() == RF_N3DS_AUDIO_FAILED);
    assert(failed.lastError() == RF_N3DS_AUDIO_ERROR_NDSP_INIT);
    failed.shutdown();
    assert(failed.status() == RF_N3DS_AUDIO_STOPPED);

    DeviceState state;
    AudioDeviceOps ops;
    ops.acquire = acquire;
    ops.startWorker = start;
    ops.stopWorker = stop;
    ops.setDevicePaused = pause;
    ops.primeSilence = prime;
    ops.release = release;
    ops.ctx = &state;

    AudioLifecycle life;
    life.bind(ops, &queue);
    assert(life.init());
    assert(life.status() == RF_N3DS_AUDIO_READY);
    assert(life.start());
    assert(life.status() == RF_N3DS_AUDIO_RUNNING);
    life.setPaused(true);
    assert(life.status() == RF_N3DS_AUDIO_PAUSED);
    life.setPaused(false);
    assert(life.status() == RF_N3DS_AUDIO_RUNNING);
    life.stop();
    assert(life.status() == RF_N3DS_AUDIO_READY);
    life.shutdown();
    assert(life.status() == RF_N3DS_AUDIO_STOPPED);
    assert(state.acquires == 1 && state.starts == 1 && state.stops == 1);
    assert(state.pauses == 2 && state.primes == 1 && state.releases == 1);
}

}

int main() {
    assert(sampleRateHz(0) == 32000);
    assert(sampleRateHz(1) == 48000);
    assert(sampleRateHz(2) == 0);
    testQueue();
    testVoices();
    testLifecycle();
    return 0;
}
