#include "ax_system.h"
#include "ax_frame_driver.h"
#include "rainfall/audio/ai/audio_engine_pc.h"
#include <cstring>

namespace rf::audio::ax {

AudioSystem& AudioSystem::instance() {
    static AudioSystem inst;
    return inst;
}

void AudioSystem::init() {
    if (initialized_) return;

    for (u32 i = 0; i < MAX_VOICES; i++) {
        voices_[i] = {};
        voices_[i].vpb.index = i;
    }

    initVoiceStacks();

    for (u32 i = 0; i < MAX_VOICES; i++) {
        pushFreeStack(&voices_[i].vpb);
    }

    auxACallback_ = nullptr;
    auxAContext_ = nullptr;
    auxBCallback_ = nullptr;
    auxBContext_ = nullptr;
    frameCallback_ = nullptr;

    maxDspCycles_ = 0x00019000;
    dspCycles_ = 0;

    if (!rfAudioEngineIsInitialized()) {
        rfAudioEngineInit();
    }

    initFrameDriver();

    initialized_ = true;
}

void AudioSystem::quit() {
    if (!initialized_) return;

    quitFrameDriver();

    initVoiceStacks();
    auxACallback_ = nullptr;
    auxBCallback_ = nullptr;
    frameCallback_ = nullptr;

    initialized_ = false;
}

void AudioSystem::initVoiceStacks() {
    freeStackSize_ = 0;
    for (u32 i = 0; i < PRIORITY_STACKS; i++) {
        stackSizes_[i] = 0;
    }
}

AXVPB* AudioSystem::popFreeStack() {
    if (freeStackSize_ == 0) return nullptr;
    return freeStack_[--freeStackSize_];
}

void AudioSystem::pushFreeStack(AXVPB* voice) {
    if (freeStackSize_ < MAX_VOICES) {
        freeStack_[freeStackSize_++] = voice;
        auto* ctx = getVoiceContext(voice);
        if (ctx) {
            ctx->allocated = false;
        }
    }
}

void AudioSystem::pushStackHead(AXVPB* voice, u32 priority) {
    if (priority >= PRIORITY_STACKS) return;

    auto& stack = priorityStacks_[priority];
    u32& size = stackSizes_[priority];

    voice->next = (size > 0) ? stack[0] : nullptr;
    voice->prev = nullptr;

    if (voice->next) {
        voice->next->prev = voice;
    }

    stack[0] = voice;
    if (size == 0 || size < MAX_VOICES) {
        size++;
    }

    voice->priority = priority;
    auto* ctx = getVoiceContext(voice);
    if (ctx) {
        ctx->allocated = true;
    }
}

AXVPB* AudioSystem::popStackFromBottom(u32 priority) {
    if (priority >= PRIORITY_STACKS) return nullptr;

    auto& stack = priorityStacks_[priority];
    u32& size = stackSizes_[priority];

    if (size == 0) return nullptr;

    AXVPB* bottom = stack[0];
    while (bottom && bottom->next) {
        bottom = bottom->next;
    }

    if (bottom) {
        removeFromStack(bottom);
    }

    return bottom;
}

void AudioSystem::removeFromStack(AXVPB* voice) {
    u32 priority = voice->priority;
    if (priority >= PRIORITY_STACKS) return;

    if (voice->prev) {
        voice->prev->next = voice->next;
    } else {
        priorityStacks_[priority][0] = voice->next;
    }

    if (voice->next) {
        voice->next->prev = voice->prev;
    }

    if (stackSizes_[priority] > 0) {
        stackSizes_[priority]--;
    }

    voice->next = nullptr;
    voice->prev = nullptr;
}

void AudioSystem::setVoiceDefault(AXVPB* voice) {
    std::memset(&voice->pb, 0, sizeof(AXPB));
    voice->callback = nullptr;
    voice->userContext = 0;
    voice->sync = 0;
    voice->depop = 0;
    voice->updateMS = 0;
    voice->updateCounter = 0;
    voice->updateTotal = 0;
    voice->updateWrite = voice->updateData;
}

VoiceContext* AudioSystem::getVoiceContext(AXVPB* voice) {
    if (!voice) return nullptr;
    u32 index = voice->index;
    if (index >= MAX_VOICES) return nullptr;
    return &voices_[index];
}

AXVPB* AudioSystem::getStackHead(u32 priority) {
    if (priority >= PRIORITY_STACKS) return nullptr;
    return stackSizes_[priority] > 0 ? priorityStacks_[priority][0] : nullptr;
}

AXVPB* AudioSystem::acquireVoice(u32 priority, void (*callback)(void*), u32 userContext) {
    if (priority == 0 || priority >= PRIORITY_STACKS) {
        return nullptr;
    }

    AXVPB* voice = popFreeStack();

    if (!voice) {
        for (u32 i = 1; i < priority; i++) {
            voice = popStackFromBottom(i);
            if (voice) {
                auto* ctx = getVoiceContext(voice);
                if (ctx && voice->pb.state == 1) {
                    ctx->needsDepop = true;
                }
                if (voice->callback) {
                    voice->callback(voice);
                }
                break;
            }
        }
    }

    if (voice) {
        pushStackHead(voice, priority);
        voice->callback = callback;
        voice->userContext = userContext;
        setVoiceDefault(voice);
    }

    return voice;
}

void AudioSystem::freeVoice(AXVPB* voice) {
    if (!voice) return;

    auto* ctx = getVoiceContext(voice);
    if (!ctx || !ctx->allocated) return;

    removeFromStack(voice);

    if (voice->pb.state == 1) {
        ctx->needsDepop = true;
    }

    setVoiceDefault(voice);
    pushFreeStack(voice);
}

void AudioSystem::setVoicePriority(AXVPB* voice, u32 priority) {
    if (!voice || priority == 0 || priority >= PRIORITY_STACKS) {
        return;
    }

    removeFromStack(voice);
    pushStackHead(voice, priority);
}

void AudioSystem::registerAuxACallback(void (*callback)(void*, void*), void* context) {
    auxACallback_ = callback;
    auxAContext_ = context;
}

void AudioSystem::registerAuxBCallback(void (*callback)(void*, void*), void* context) {
    auxBCallback_ = callback;
    auxBContext_ = context;
}

void AudioSystem::registerCallback(AXCallback callback) {
    frameCallback_ = callback;
}

void AudioSystem::initProfile(AXPROFILE* profile, u32 maxProfiles) {
    if (!profile || maxProfiles == 0) return;

    profiles_ = profile;
    maxProfiles_ = maxProfiles;
    currentProfile_ = 0;
    profileInitialized_ = true;
}

u32 AudioSystem::getProfile() {
    u32 result = currentProfile_;
    if (result > 0) {
        result--;
    }
    currentProfile_ = 0;
    return result;
}

AXPROFILE* AudioSystem::getCurrentProfile() {
    if (!profileInitialized_ || !profiles_) {
        return nullptr;
    }

    AXPROFILE* profile = &profiles_[currentProfile_];
    currentProfile_ = (currentProfile_ + 1) % maxProfiles_;
    return profile;
}

void AudioSystem::serviceVoice(AXVPB* voice) {
    if (!voice) return;

    voice->sync = 0;
    auto* ctx = getVoiceContext(voice);
    if (ctx) {
        ctx->needsDepop = false;
    }
}

void AudioSystem::processAux() {
    if (auxACallback_) {
        auxACallback_(nullptr, auxAContext_);
    }
    if (auxBCallback_) {
        auxBCallback_(nullptr, auxBContext_);
    }
}

void AudioSystem::frame() {
    if (!initialized_) return;

    for (u32 priority = 1; priority < PRIORITY_STACKS; priority++) {
        AXVPB* voice = getStackHead(priority);
        while (voice) {
            serviceVoice(voice);
            voice = voice->next;
        }
    }

    processAux();

    if (frameCallback_) {
        frameCallback_();
    }
}

} // namespace rf::audio::ax
