#pragma once
#ifndef RAINFALL_PLATFORM_N3DS_RUNTIME_H
#define RAINFALL_PLATFORM_N3DS_RUNTIME_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum RFN3DSPlatformEvent : uint8_t {
    RF_N3DS_EVENT_SUSPEND = 1,
    RF_N3DS_EVENT_RESUME  = 2,
    RF_N3DS_EVENT_EXIT    = 3,
};

#define RF_N3DS_EVENT_CAPACITY 8

void rfN3dsPlatformResetEvents(void) noexcept;

bool rfN3dsPlatformPostEvent(RFN3DSPlatformEvent event) noexcept;

bool rfN3dsPlatformPopEvent(RFN3DSPlatformEvent* event) noexcept;

bool rfN3dsPlatformIsSuspended(void) noexcept;

uint32_t rfN3dsPlatformEventOverflows(void) noexcept;

#ifdef __cplusplus
}
#endif

#endif
