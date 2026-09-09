#pragma once
#ifndef RAINFALL_INPUT_BACKEND_N3DS_INPUT_H
#define RAINFALL_INPUT_BACKEND_N3DS_INPUT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct RFN3DSHidSnapshot {
    uint32_t held;
    int16_t  circleX;
    int16_t  circleY;
    int16_t  cstickX;
    int16_t  cstickY;
    uint16_t touchX;
    uint16_t touchY;
    bool     touchValid;
    bool     cstickValid;
    bool     connected;
};

struct RFN3DSTouchSnapshot {
    uint16_t x;
    uint16_t y;
    bool     valid;
};

void rfN3dsInputReset(void) noexcept;

void rfN3dsInputApplySnapshot(const struct RFN3DSHidSnapshot* snapshot) noexcept;

void rfN3dsInputPoll(void) noexcept;

uint32_t rfN3dsInputPollMappedButtons(void) noexcept;

bool rfN3dsInputConsumeExitRequested(void) noexcept;

struct RFN3DSTouchSnapshot rfN3dsInputGetTouch(void) noexcept;

void rfN3dsInputInstallDefaultBindings(void) noexcept;

void rfN3dsInputSetCStickAvailable(bool available) noexcept;

#ifdef __cplusplus
}
#endif

#endif
