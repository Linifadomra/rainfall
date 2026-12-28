#pragma once

#include "dolphin/pad.h"

namespace rainfall::pad {

struct Status {
    u16   button;
    float stickX, stickY;
    float substickX, substickY;
    u8    triggerL, triggerR;
    u8    analogA, analogB;
};

class ISource {
public:
    virtual ~ISource() = default;
    virtual bool IsConnected()         = 0;
    virtual void Read(Status* out)     = 0;
    virtual void Reset()               {}
    virtual void SetMotor(u32 command) {}
    virtual void Tick()                {} // called once per frame, all active channels
};

void tickAll();
void registerSource(int channel, ISource* source);
ISource* getSource(int channel);

void setMaxChannels(int count);
int  GetMaxChannels();

namespace internal {

ISource* getSource(int channel);

} // namespace internal

} // namespace pad
