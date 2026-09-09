#pragma once
#ifndef RAINFALL_INPUT_BACKEND_N3DS_HID_CODES_H
#define RAINFALL_INPUT_BACKEND_N3DS_HID_CODES_H

#include <stdint.h>

#define RF_N3DS_KEY_A      (UINT32_C(1) << 0)
#define RF_N3DS_KEY_B      (UINT32_C(1) << 1)
#define RF_N3DS_KEY_SELECT (UINT32_C(1) << 2)
#define RF_N3DS_KEY_START  (UINT32_C(1) << 3)
#define RF_N3DS_KEY_DRIGHT (UINT32_C(1) << 4)
#define RF_N3DS_KEY_DLEFT  (UINT32_C(1) << 5)
#define RF_N3DS_KEY_DUP    (UINT32_C(1) << 6)
#define RF_N3DS_KEY_DDOWN  (UINT32_C(1) << 7)
#define RF_N3DS_KEY_R      (UINT32_C(1) << 8)
#define RF_N3DS_KEY_L      (UINT32_C(1) << 9)
#define RF_N3DS_KEY_X      (UINT32_C(1) << 10)
#define RF_N3DS_KEY_Y      (UINT32_C(1) << 11)
#define RF_N3DS_KEY_ZL     (UINT32_C(1) << 14)
#define RF_N3DS_KEY_ZR     (UINT32_C(1) << 15)
#define RF_N3DS_KEY_TOUCH  (UINT32_C(1) << 20)

enum {
    RF_N3DS_BTN_A          = 0,
    RF_N3DS_BTN_B          = 1,
    RF_N3DS_BTN_X          = 2,
    RF_N3DS_BTN_Y          = 3,
    RF_N3DS_BTN_L          = 4,
    RF_N3DS_BTN_R          = 5,
    RF_N3DS_BTN_ZL         = 6,
    RF_N3DS_BTN_START      = 7,
    RF_N3DS_BTN_DPAD_UP    = 8,
    RF_N3DS_BTN_DPAD_DOWN  = 9,
    RF_N3DS_BTN_DPAD_LEFT  = 10,
    RF_N3DS_BTN_DPAD_RIGHT = 11,
    RF_N3DS_BTN_COUNT      = 12,
};

enum {
    RF_N3DS_AXIS_LEFTX  = 0,
    RF_N3DS_AXIS_LEFTY  = 1,
    RF_N3DS_AXIS_RIGHTX = 2,
    RF_N3DS_AXIS_RIGHTY = 3,
    RF_N3DS_AXIS_COUNT  = 4,
};

#define RF_N3DS_CIRCLE_RANGE 156
#define RF_N3DS_CSTICK_RANGE 146

#define RF_N3DS_AXIS_POLL_THRESHOLD 0.6f

#endif
