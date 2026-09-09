
#include "rainfall/platform/n3ds_runtime.h"

#include <cstdint>

namespace {

RFN3DSPlatformEvent s_events[RF_N3DS_EVENT_CAPACITY];

uint32_t s_write = 0;
uint32_t s_read = 0;
uint32_t s_overflows = 0;
bool     s_suspended = false;

uint32_t depth() { return s_write - s_read; }

void enqueue(RFN3DSPlatformEvent event) {
    s_events[s_write % RF_N3DS_EVENT_CAPACITY] = event;
    s_write++;
}

}

extern "C" void rfN3dsPlatformResetEvents(void) noexcept {
    s_write = 0;
    s_read = 0;
    s_overflows = 0;
    s_suspended = false;
    for (RFN3DSPlatformEvent& e : s_events) {
        e = RF_N3DS_EVENT_SUSPEND;
    }
}

extern "C" bool rfN3dsPlatformPostEvent(RFN3DSPlatformEvent event) noexcept {
    switch (event) {
        case RF_N3DS_EVENT_SUSPEND:
            if (s_suspended) return true;
            s_suspended = true;
            break;

        case RF_N3DS_EVENT_RESUME:
            if (!s_suspended) return true;
            s_suspended = false;
            break;

        case RF_N3DS_EVENT_EXIT:
            for (uint32_t i = s_read; i != s_write; i++) {
                if (s_events[i % RF_N3DS_EVENT_CAPACITY] == RF_N3DS_EVENT_EXIT) {
                    return true;
                }
            }
            if (depth() >= RF_N3DS_EVENT_CAPACITY) {
                s_write--;
                enqueue(RF_N3DS_EVENT_EXIT);
                s_overflows++;
                return true;
            }
            enqueue(RF_N3DS_EVENT_EXIT);
            return true;
    }

    if (depth() >= RF_N3DS_EVENT_CAPACITY) {
        s_overflows++;
        return false;
    }
    enqueue(event);
    return true;
}

extern "C" bool rfN3dsPlatformPopEvent(RFN3DSPlatformEvent* event) noexcept {
    if (event == nullptr) return false;
    if (s_write == s_read) return false;

    *event = s_events[s_read % RF_N3DS_EVENT_CAPACITY];
    s_read++;
    return true;
}

extern "C" bool rfN3dsPlatformIsSuspended(void) noexcept { return s_suspended; }

extern "C" uint32_t rfN3dsPlatformEventOverflows(void) noexcept {
    return s_overflows;
}
