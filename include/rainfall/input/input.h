#pragma once
#ifndef RAINFALL_INPUT_H
#define RAINFALL_INPUT_H

enum RF_InputSourceType {
    RF_SRC_NONE             = 0,
    RF_SRC_KEYBOARD         = 1,
    RF_SRC_GAMEPAD_BUTTON   = 2,
    RF_SRC_GAMEPAD_AXIS_POS = 3,
    RF_SRC_GAMEPAD_AXIS_NEG = 4,
    RF_SRC_GYRO             = 5,
    RF_SRC_TOUCH            = 6,
    RF_SRC_WIIMOTE_BUTTON   = 7,
    RF_SRC_WIIMOTE_IR       = 8,
    RF_SRC_WIIMOTE_MOTION   = 9,
    RF_SRC_NUNCHUK_STICK    = 10,
    RF_SRC_NUNCHUK_MOTION   = 11,
    RF_SRC_MOUSE_BUTTON     = 12,
};

#define RF_GC_BINDING_SLOTS  2
#define RF_WII_BINDING_SLOTS 4

enum RF_Profile {
    RF_PROFILE_GAMECUBE = 0,
    RF_PROFILE_WII      = 1,
};

struct RF_InputBinding {
    RF_InputSourceType type;
    int code;
};

enum RF_InputDevice {
    RF_INPUT_DEVICE_KEYBOARD_MOUSE = 0,
    RF_INPUT_DEVICE_GAMEPAD        = 1,
    RF_INPUT_DEVICE_GYRO           = 2,
    RF_INPUT_DEVICE_TOUCH          = 3,
    RF_INPUT_DEVICE_WIIMOTE        = 4,
};

void RF_FormatBinding(RF_InputBinding b, char* buf, int bufSize);

bool RF_ParseBinding(const char* str, RF_InputBinding* out);

inline RF_InputBinding RF_BindingNone() {
    return { RF_SRC_NONE, 0 };
}

#endif
