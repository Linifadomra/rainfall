
#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/backend/n3ds_hid_codes.h"
#include "rainfall/input/backend/n3ds_input.h"
#include "rainfall/input/gamepad.h"
#include "rainfall/input/hooks.h"

#include <cstring>

extern "C" void rfInputBackend_NoteActiveDevice(RF_InputDevice device);
extern "C" void rfInputBackend_NoteGamepadButton(int device, int button, bool down);
extern "C" void rfInputBackend_NoteGamepadAxis(int device, int axis, float value);
extern "C" void rfInputBackend_NoteGamepadBindingButton(int device, int button);
extern "C" void rfInputBackend_NoteGamepadAxisPoll(int device, int axis, bool positive);
extern "C" void rfInputBackend_NoteGamepadConnected(int device, bool connected);

static constexpr int kN3dsGamepadDevice = 0;

namespace {

static_assert(RF_N3DS_BTN_COUNT <= RF_INPUT_GAMEPAD_BUTTON_COUNT,
              "N3DS button codes must fit Rainfall's gamepad button array");
static_assert(RF_N3DS_AXIS_COUNT <= RF_INPUT_GAMEPAD_AXIS_COUNT,
              "N3DS axis codes must fit Rainfall's gamepad axis array");

static_assert(PAD_TRIGGER_Z == 0x0010, "PAD_TRIGGER_Z drifted from 0x0010");
static_assert(PAD_BUTTON_A == 0x0100, "PAD_BUTTON_A drifted from 0x0100");
static_assert(PAD_BUTTON_B == 0x0200, "PAD_BUTTON_B drifted from 0x0200");
static_assert(PAD_BUTTON_START == 0x1000, "PAD_BUTTON_START drifted from 0x1000");
static_assert(PAD_TRIGGER_L == 0x0040, "PAD_TRIGGER_L drifted from 0x0040");
static_assert(PAD_TRIGGER_R == 0x0020, "PAD_TRIGGER_R drifted from 0x0020");

struct KeyMapping {
    uint32_t key;
    int      button;
};

constexpr KeyMapping kKeyMappings[] = {
    { RF_N3DS_KEY_A,      RF_N3DS_BTN_A          },
    { RF_N3DS_KEY_B,      RF_N3DS_BTN_B          },
    { RF_N3DS_KEY_X,      RF_N3DS_BTN_X          },
    { RF_N3DS_KEY_Y,      RF_N3DS_BTN_Y          },
    { RF_N3DS_KEY_L,      RF_N3DS_BTN_L          },
    { RF_N3DS_KEY_R,      RF_N3DS_BTN_R          },
    { RF_N3DS_KEY_ZL,     RF_N3DS_BTN_ZL         },
    { RF_N3DS_KEY_START,  RF_N3DS_BTN_START      },
    { RF_N3DS_KEY_DUP,    RF_N3DS_BTN_DPAD_UP    },
    { RF_N3DS_KEY_DDOWN,  RF_N3DS_BTN_DPAD_DOWN  },
    { RF_N3DS_KEY_DLEFT,  RF_N3DS_BTN_DPAD_LEFT  },
    { RF_N3DS_KEY_DRIGHT, RF_N3DS_BTN_DPAD_RIGHT },
};

uint32_t             s_prevHeld = 0;
bool                 s_exitRequested = false;
bool                 s_connected = false;
bool                 s_cstickAvailable = false;
RFN3DSTouchSnapshot  s_touch{};
float                s_prevAxes[RF_N3DS_AXIS_COUNT] = {};

RF_InputBinding s_bindings[GC_ACTION_COUNT * 2];

float normalizeAxis(int32_t raw, int32_t range) noexcept {
    const float v = static_cast<float>(raw) / static_cast<float>(range);
    if (v > 1.0f) return 1.0f;
    if (v < -1.0f) return -1.0f;
    return v;
}

void noteAxis(int axis, float value) noexcept {
    rfInputBackend_NoteGamepadAxis(kN3dsGamepadDevice, axis, value);

    const float mag = value < 0.0f ? -value : value;
    const float prevMag = s_prevAxes[axis] < 0.0f ? -s_prevAxes[axis] : s_prevAxes[axis];
    if (mag > RF_N3DS_AXIS_POLL_THRESHOLD && prevMag <= RF_N3DS_AXIS_POLL_THRESHOLD) {
        rfInputBackend_NoteGamepadAxisPoll(kN3dsGamepadDevice, axis, value > 0.0f);
    }
    s_prevAxes[axis] = value;
}

void clearToNeutral() noexcept {
    for (const KeyMapping& m : kKeyMappings) {
        rfInputBackend_NoteGamepadButton(kN3dsGamepadDevice, m.button, false);
    }
    for (int axis = 0; axis < RF_N3DS_AXIS_COUNT; axis++) {
        rfInputBackend_NoteGamepadAxis(kN3dsGamepadDevice, axis, 0.0f);
        s_prevAxes[axis] = 0.0f;
    }
    s_touch = RFN3DSTouchSnapshot{};
    s_prevHeld = 0;
    s_connected = false;
    rfInputBackend_NoteGamepadConnected(kN3dsGamepadDevice, false);
}

void bind(int action, int slot, RF_InputSourceType type, int code) noexcept {
    s_bindings[action * 2 + slot] = RF_InputBinding{ type, code };
}

}

extern "C" void rfN3dsInputReset(void) noexcept {
    clearToNeutral();
    s_exitRequested = false;
}

extern "C" void rfN3dsInputSetCStickAvailable(bool available) noexcept {
    s_cstickAvailable = available;
}

extern "C" void rfN3dsInputApplySnapshot(const RFN3DSHidSnapshot* snapshot) noexcept {
    if (snapshot == nullptr || !snapshot->connected) {
        clearToNeutral();
        return;
    }

    const uint32_t held = snapshot->held;

    if ((held & RF_N3DS_KEY_SELECT) != 0 &&
        (s_prevHeld & RF_N3DS_KEY_SELECT) == 0) {
        s_exitRequested = true;
    }

    for (const KeyMapping& m : kKeyMappings) {
        const bool down = (held & m.key) != 0;
        const bool wasDown = (s_prevHeld & m.key) != 0;
        rfInputBackend_NoteGamepadButton(kN3dsGamepadDevice, m.button, down);
        if (down && !wasDown) {
            rfInputBackend_NoteGamepadBindingButton(kN3dsGamepadDevice, m.button);
        }
    }

    noteAxis(RF_N3DS_AXIS_LEFTX,
             normalizeAxis(snapshot->circleX, RF_N3DS_CIRCLE_RANGE));
    noteAxis(RF_N3DS_AXIS_LEFTY,
             normalizeAxis(-static_cast<int32_t>(snapshot->circleY),
                           RF_N3DS_CIRCLE_RANGE));

    if (snapshot->cstickValid) {
        noteAxis(RF_N3DS_AXIS_RIGHTX,
                 normalizeAxis(snapshot->cstickX, RF_N3DS_CSTICK_RANGE));
        noteAxis(RF_N3DS_AXIS_RIGHTY,
                 normalizeAxis(-static_cast<int32_t>(snapshot->cstickY),
                               RF_N3DS_CSTICK_RANGE));
    } else {
        noteAxis(RF_N3DS_AXIS_RIGHTX, 0.0f);
        noteAxis(RF_N3DS_AXIS_RIGHTY, 0.0f);
    }

    if (snapshot->touchValid) {
        s_touch.x = snapshot->touchX;
        s_touch.y = snapshot->touchY;
        s_touch.valid = true;
    } else {
        s_touch = RFN3DSTouchSnapshot{};
    }

    s_connected = true;
    s_prevHeld = held;
    rfInputBackend_NoteGamepadConnected(kN3dsGamepadDevice, true);
    rfInputBackend_NoteActiveDevice(RF_INPUT_DEVICE_GAMEPAD);
}

extern "C" uint32_t rfN3dsInputPollMappedButtons(void) noexcept {
    PADStatus pad;
    std::memset(&pad, 0, sizeof(pad));
    rfInputHooks_Read(&pad);
    return static_cast<uint32_t>(pad.button);
}

extern "C" bool rfN3dsInputConsumeExitRequested(void) noexcept {
    const bool requested = s_exitRequested;
    s_exitRequested = false;
    return requested;
}

extern "C" RFN3DSTouchSnapshot rfN3dsInputGetTouch(void) noexcept {
    return s_touch;
}

extern "C" void rfN3dsInputInstallDefaultBindings(void) noexcept {
    std::memset(s_bindings, 0, sizeof(s_bindings));
    for (RF_InputBinding& b : s_bindings) {
        b = RF_BindingNone();
    }

    bind(GC_A,     0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_A);
    bind(GC_B,     0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_B);
    bind(GC_X,     0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_X);
    bind(GC_Y,     0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_Y);
    bind(GC_L,     0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_L);
    bind(GC_R,     0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_R);
    bind(GC_Z,     0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_ZL);
    bind(GC_START, 0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_START);

    bind(GC_DPAD_UP,    0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_DPAD_UP);
    bind(GC_DPAD_DOWN,  0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_DPAD_DOWN);
    bind(GC_DPAD_LEFT,  0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_DPAD_LEFT);
    bind(GC_DPAD_RIGHT, 0, RF_SRC_GAMEPAD_BUTTON, RF_N3DS_BTN_DPAD_RIGHT);

    bind(GC_STICK_UP,    0, RF_SRC_GAMEPAD_AXIS_NEG, RF_N3DS_AXIS_LEFTY);
    bind(GC_STICK_DOWN,  0, RF_SRC_GAMEPAD_AXIS_POS, RF_N3DS_AXIS_LEFTY);
    bind(GC_STICK_LEFT,  0, RF_SRC_GAMEPAD_AXIS_NEG, RF_N3DS_AXIS_LEFTX);
    bind(GC_STICK_RIGHT, 0, RF_SRC_GAMEPAD_AXIS_POS, RF_N3DS_AXIS_LEFTX);

    bind(GC_CSTICK_UP,    0, RF_SRC_GAMEPAD_AXIS_NEG, RF_N3DS_AXIS_RIGHTY);
    bind(GC_CSTICK_DOWN,  0, RF_SRC_GAMEPAD_AXIS_POS, RF_N3DS_AXIS_RIGHTY);
    bind(GC_CSTICK_LEFT,  0, RF_SRC_GAMEPAD_AXIS_NEG, RF_N3DS_AXIS_RIGHTX);
    bind(GC_CSTICK_RIGHT, 0, RF_SRC_GAMEPAD_AXIS_POS, RF_N3DS_AXIS_RIGHTX);

    rfInput_RegisterBindings(s_bindings, GC_ACTION_COUNT);

    rfInput_RegisterGamepadDevice(0);
}

extern "C" bool rfGamepadIsConnected(int device) {
    if (device != 0) return false;
    return s_connected;
}

extern "C" void rfGamepadInitAttached(void) {
    rfN3dsInputReset();
    rfInputBackend_NoteActiveDevice(RF_INPUT_DEVICE_GAMEPAD);
}

extern "C" const char* rfGamepadGetName(int device) {
    (void)device;
    return "New Nintendo 3DS";
}

extern "C" void rfGamepadRumble(int device, u16 lowFreq, u16 highFreq, u32 durationMs) {
    (void)device;
    (void)lowFreq;
    (void)highFreq;
    (void)durationMs;
}

extern "C" void rfGamepadStopRumble(int device) { (void)device; }

extern "C" void rfInputProcessEvent(void* event) { (void)event; }

#ifdef __3DS__

#include "rainfall/platform/ctru_compat.h"

static_assert(RF_N3DS_KEY_A      == KEY_A,      "KEY_A mirror drift");
static_assert(RF_N3DS_KEY_B      == KEY_B,      "KEY_B mirror drift");
static_assert(RF_N3DS_KEY_SELECT == KEY_SELECT, "KEY_SELECT mirror drift");
static_assert(RF_N3DS_KEY_START  == KEY_START,  "KEY_START mirror drift");
static_assert(RF_N3DS_KEY_DRIGHT == KEY_DRIGHT, "KEY_DRIGHT mirror drift");
static_assert(RF_N3DS_KEY_DLEFT  == KEY_DLEFT,  "KEY_DLEFT mirror drift");
static_assert(RF_N3DS_KEY_DUP    == KEY_DUP,    "KEY_DUP mirror drift");
static_assert(RF_N3DS_KEY_DDOWN  == KEY_DDOWN,  "KEY_DDOWN mirror drift");
static_assert(RF_N3DS_KEY_R      == KEY_R,      "KEY_R mirror drift");
static_assert(RF_N3DS_KEY_L      == KEY_L,      "KEY_L mirror drift");
static_assert(RF_N3DS_KEY_X      == KEY_X,      "KEY_X mirror drift");
static_assert(RF_N3DS_KEY_Y      == KEY_Y,      "KEY_Y mirror drift");
static_assert(RF_N3DS_KEY_ZL     == KEY_ZL,     "KEY_ZL mirror drift");
static_assert(RF_N3DS_KEY_ZR     == KEY_ZR,     "KEY_ZR mirror drift");
static_assert(RF_N3DS_KEY_TOUCH  == KEY_TOUCH,  "KEY_TOUCH mirror drift");

extern "C" void rfN3dsInputPoll(void) noexcept {
    hidScanInput();

    RFN3DSHidSnapshot snapshot{};
    snapshot.held = static_cast<uint32_t>(hidKeysHeld());
    snapshot.connected = true;

    circlePosition circle{};
    hidCircleRead(&circle);
    snapshot.circleX = circle.dx;
    snapshot.circleY = circle.dy;

    if (s_cstickAvailable) {
        irrstScanInput();
        circlePosition cstick{};
        irrstCstickRead(&cstick);
        snapshot.cstickX = cstick.dx;
        snapshot.cstickY = cstick.dy;
        snapshot.cstickValid = true;
    }

    if ((snapshot.held & RF_N3DS_KEY_TOUCH) != 0) {
        touchPosition touch{};
        hidTouchRead(&touch);
        snapshot.touchX = touch.px;
        snapshot.touchY = touch.py;
        snapshot.touchValid = true;
    }

    rfN3dsInputApplySnapshot(&snapshot);
}

#else

extern "C" void rfN3dsInputPoll(void) noexcept {
}

#endif
