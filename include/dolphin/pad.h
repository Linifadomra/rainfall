#ifndef DOLPHIN_PAD_H
#define DOLPHIN_PAD_H

#include "dolphin/types.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PAD_MAX_CONTROLLERS 4

#define PAD_CHAN0   0
#define PAD_CHAN1   1
#define PAD_CHAN2   2
#define PAD_CHAN3   3
#define PAD_CHANMAX 4

#define PAD_CHAN0_BIT 0x80000000
#define PAD_CHAN1_BIT 0x40000000
#define PAD_CHAN2_BIT 0x20000000
#define PAD_CHAN3_BIT 0x10000000

#define PAD_SPEC_0 0
#define PAD_SPEC_1 1
#define PAD_SPEC_2 2
#define PAD_SPEC_3 3
#define PAD_SPEC_4 4
#define PAD_SPEC_5 5

#define PAD_BUTTON_LEFT  0x0001
#define PAD_BUTTON_RIGHT 0x0002
#define PAD_BUTTON_DOWN  0x0004
#define PAD_BUTTON_UP    0x0008
#define PAD_TRIGGER_Z    0x0010
#define PAD_TRIGGER_R    0x0020
#define PAD_TRIGGER_L    0x0040
#define PAD_BUTTON_A     0x0100
#define PAD_BUTTON_B     0x0200
#define PAD_BUTTON_X     0x0400
#define PAD_BUTTON_Y     0x0800
#define PAD_BUTTON_START 0x1000
#define PAD_BUTTON_MENU  0x1000

#define PAD_STICK_UP        (1 << 16)  // 0x00010000
#define PAD_STICK_DOWN      (1 << 17)  // 0x00020000
#define PAD_STICK_LEFT      (1 << 18)  // 0x00040000
#define PAD_STICK_RIGHT     (1 << 19)  // 0x00080000

#define PAD_SUBSTICK_UP     (1 << 20)  // 0x00100000
#define PAD_SUBSTICK_DOWN   (1 << 21)  // 0x00200000
#define PAD_SUBSTICK_LEFT   (1 << 22)  // 0x00400000
#define PAD_SUBSTICK_RIGHT  (1 << 23)  // 0x00800000

#define PAD_TRIGGER_LR      (1 << 31)  // 0x80000000

#define PAD_CONFIRM         (1ULL << 32) // 0x100000000
#define PAD_CANCEL          (1ULL << 33) // 0x200000000
#define PAD_LR_START        (1ULL << 34) // 0x400000000
#define PAD_LRA_START       (1ULL << 35) // 0x800000000

#define PAD_ANY_UP          (1ULL << 36) // 0x1000000000
#define PAD_ANY_DOWN        (1ULL << 37) // 0x2000000000
#define PAD_ANY_LEFT        (1ULL << 38) // 0x4000000000
#define PAD_ANY_RIGHT       (1ULL << 39) // 0x8000000000

#define PAD_ERR_NONE             0
#define PAD_ERR_NO_CONTROLLER   -1
#define PAD_ERR_NOT_READY       -2
#define PAD_ERR_TRANSFER       -3

#define RES_WIRELESS_LITE       0x40000

#define PAD_ALL                                                                                                                          \
    (PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT | PAD_BUTTON_DOWN | PAD_BUTTON_UP | PAD_TRIGGER_Z | PAD_TRIGGER_R | PAD_TRIGGER_L | PAD_BUTTON_A \
     | PAD_BUTTON_B | PAD_BUTTON_X | PAD_BUTTON_Y | PAD_BUTTON_MENU | 0x2000 | 0x0080)

#define PADButtonDown(buttonLast, button) ((u16)(((buttonLast) ^ (button)) & (button)))
#define PADButtonUp(buttonLast, button)   ((u16)(((buttonLast) ^ (button)) & (buttonLast)))

#define PAD_ERR_NONE            0
#define PAD_ERR_NO_CONTROLLER  -1
#define PAD_ERR_NOT_READY      -2
#define PAD_ERR_TRANSFER       -3

#define PAD_MOTOR_STOP      0
#define PAD_MOTOR_RUMBLE    1
#define PAD_MOTOR_STOP_HARD 2

#define PAD_MIN_STICK_READ 32

#define PAD_ANALOG_MODE_0 0
#define PAD_ANALOG_MODE_1 1
#define PAD_ANALOG_MODE_2 2
#define PAD_ANALOG_MODE_3 3

#define PAD_MODE_0 0
#define PAD_MODE_1 1
#define PAD_MODE_2 2
#define PAD_MODE_3 3
#define PAD_MODE_4 4
#define PAD_MODE_5 5
#define PAD_MODE_6 6
#define PAD_MODE_7 7

#define PADStartMotor(chan)    PADControlMotor((chan), PAD_MOTOR_RUMBLE)
#define PADStopMotorHard(chan) PADControlMotor((chan), PAD_MOTOR_STOP_HARD)
#define PADStopMotor(chan)     PADControlMotor((chan), PAD_MOTOR_STOP)

typedef struct PADStatus {
    u16 button;
#if RAINFALL_PAD_FLOAT_STICKS
    f32 stickX;
    f32 stickY;
    f32 substickX;
    f32 substickY;
    u8 triggerL;
    u8 triggerR;
    u8 analogA;
    u8 analogB;
#else
    s8 stickX;
    s8 stickY;
    s8 substickX;
    s8 substickY;
    union {
        u8 triggerLeft;
        u8 triggerL;
    };
    union {
        u8 triggerRight;
        u8 triggerR;
    };
    u8 analogA;
    u8 analogB;
    s8 err;
#endif
} PADStatus;

typedef struct PADClampRegion {
    u8 minTrigger;
    u8 maxTrigger;
    s8 minStick;
    s8 maxStick;
    s8 xyStick;
    s8 minSubstick;
    s8 maxSubstick;
    s8 xySubstick;
    s8 radStick;
    s8 radSubstick;
} PADClampRegion;

typedef void (*PADSamplingCallback)(void);

#if !RAINFALL_PAD_FLOAT_STICKS
#if defined(__cplusplus) && __cplusplus >= 201103L
static_assert(sizeof(PADStatus) == 12, "PADStatus layout");
static_assert(offsetof(PADStatus, stickX) == 2, "PADStatus::stickX");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(PADStatus) == 12, "PADStatus layout");
_Static_assert(offsetof(PADStatus, stickX) == 2, "PADStatus::stickX");
#endif
#endif

BOOL PADInit(void);
BOOL PADReset(u32 mask);
#if OS_BUILD_VERSION >= 20011002L
u32 PADRead(PADStatus* status);
#else
void PADRead(PADStatus* status);
#endif
void PADSetSamplingRate(u32 msec);
#if OS_BUILD_VERSION >= 20011002L && OS_BUILD_VERSION < 20011217L
void __PADRefreshSamplingRate(void);
#endif
void PADClamp(PADStatus* status);
void PADClampCircle(PADStatus* status);
void PADControlAllMotors(const u32* commandArray);
void PADControlMotor(s32 chan, u32 command);
BOOL PADRecalibrate(u32 mask);
BOOL PADSync(void);
void PADSetAnalogMode(u32 mode);
BOOL PADSetSpec(u32 spec);
u32 PADGetSpec(void);
int PADGetType(s32 chan, u32* type);
BOOL __PADDisableRecalibration(BOOL disable);
BOOL PADIsBarrel(s32 chan);
void __PADTestSamplingRate(u32 tvmode);
#if OS_BUILD_VERSION >= 20011112L
PADSamplingCallback PADSetSamplingCallback(PADSamplingCallback callback);
#else
void PADSetSamplingCallback(PADSamplingCallback callback);
#endif

#ifdef __cplusplus
}
#endif

#endif /* DOLPHIN_PAD_H */
