#pragma once

#include "dolphin/ax.h"
#include <array>

namespace rf::audio::ax {

constexpr u32 MAX_VOICES = AX_MAX_VOICES;
constexpr u32 PRIORITY_STACKS = AX_PRIORITY_STACKS;

struct VoiceContext {
    AXVPB vpb;
    bool allocated{false};
    bool needsDepop{false};
};

class AudioSystem {
public:
    static AudioSystem& instance();

    void init();
    void quit();
    bool isInitialized() const { return initialized_; }

    AXVPB* acquireVoice(u32 priority, void (*callback)(void*), u32 userContext);
    void freeVoice(AXVPB* voice);
    void setVoicePriority(AXVPB* voice, u32 priority);

    void registerAuxACallback(void (*callback)(void*, void*), void* context);
    void registerAuxBCallback(void (*callback)(void*, void*), void* context);

    void registerCallback(AXCallback callback);
    AXCallback getCallback() const { return frameCallback_; }

    void initProfile(AXPROFILE* profile, u32 maxProfiles);
    u32 getProfile();
    AXPROFILE* getCurrentProfile();

    void setMaxDspCycles(u32 cycles) { maxDspCycles_ = cycles; }
    u32 getMaxDspCycles() const { return maxDspCycles_; }
    u32 getDspCycles() const { return dspCycles_; }

    VoiceContext* getVoiceContext(AXVPB* voice);
    AXVPB* getStackHead(u32 priority);

    void frame();

private:
    AudioSystem() = default;

    bool initialized_{false};
    std::array<VoiceContext, MAX_VOICES> voices_;
    std::array<AXVPB*, MAX_VOICES> freeStack_;
    u32 freeStackSize_{0};
    std::array<std::array<AXVPB*, MAX_VOICES>, PRIORITY_STACKS> priorityStacks_;
    std::array<u32, PRIORITY_STACKS> stackSizes_{};

    void (*auxACallback_)(void*, void*){nullptr};
    void* auxAContext_{nullptr};
    void (*auxBCallback_)(void*, void*){nullptr};
    void* auxBContext_{nullptr};

    AXCallback frameCallback_{nullptr};

    AXPROFILE* profiles_{nullptr};
    u32 maxProfiles_{0};
    u32 currentProfile_{0};
    bool profileInitialized_{false};

    u32 maxDspCycles_{0};
    u32 dspCycles_{0};

    void initVoiceStacks();
    AXVPB* popFreeStack();
    void pushFreeStack(AXVPB* voice);
    void pushStackHead(AXVPB* voice, u32 priority);
    AXVPB* popStackFromBottom(u32 priority);
    void removeFromStack(AXVPB* voice);
    void setVoiceDefault(AXVPB* voice);
    void serviceVoice(AXVPB* voice);
    void processAux();
};

} // namespace rf::audio::ax
