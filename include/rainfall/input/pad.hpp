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

void TickAll();
void RegisterSource(int channel, ISource* source);

void SetMaxChannels(int count);
int  GetMaxChannels();

namespace internal {

ISource* GetSource(int channel);

} // namespace internal

} // namespace pad
