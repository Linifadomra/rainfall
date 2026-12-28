#ifndef _DOLPHIN_OS_OSTIME_H
#define _DOLPHIN_OS_OSTIME_H

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

////////// CLOCK UTILS ///////////

// Time and tick typedefs for convenience.
typedef s64 OSTime;
typedef u32 OSTick;

// Clock speeds.
extern u32 __OSBusClock AT_ADDRESS(OS_BASE_CACHED | 0x00F8);
extern u32 __OSCoreClock AT_ADDRESS(OS_BASE_CACHED | 0x00FC);

OSTime __OSGetSystemTime();

#define OS_TIMER_CLOCK     40500000
#define OS_BUS_CLOCK       162000000
#define OS_CORE_CLOCK      486000000

#define OS_TIME_SPEED (OS_BUS_CLOCK / 4)

#define OS_TICKS_TO_SEC(x) (((OSTime)(x)) / (OS_TIME_SPEED))
#define OS_TICKS_TO_MSEC(x) (((OSTime)(x)) / (OS_TIME_SPEED / 1000))
#define OS_TICKS_TO_USEC(x) ((((OSTime)(x)) * 8) / (OS_TIME_SPEED / 125000))
#define OS_TICKS_TO_NSEC(x) ((((OSTime)(x)) * 8000) / (OS_TIME_SPEED / 125000))

#define OS_SEC_TO_TICKS(x) ((OSTime)(x) * (OS_TIME_SPEED))
#define OS_MSEC_TO_TICKS(x) ((OSTime)(x) * (OS_TIME_SPEED / 1000))
#define OS_USEC_TO_TICKS(x) (((OSTime)(x) * (OS_TIME_SPEED / 125000)) / 8)
#define OS_NSEC_TO_TICKS(x) (((OSTime)(x) * (OS_TIME_SPEED / 125000)) / 8000)

#define USEC_MAX 1000
#define MSEC_MAX 1000
#define MONTH_MAX 12
#define WEEK_DAY_MAX 7
#define YEAR_DAY_MAX 365

#define SECS_IN_MIN 60
#define SECS_IN_HOUR (SECS_IN_MIN * 60)
#define SECS_IN_DAY (SECS_IN_HOUR * 24)
#define SECS_IN_YEAR (SECS_IN_DAY * 365)

#define BIAS 0xB2575

// Tick conversions.

// Pre-defined (may need adjustments later)
#define OSTicksToCycles(ticks)       ((((OSTime)(ticks)) * ((OS_CORE_CLOCK * 2) / OS_TIMER_CLOCK)) / 2)
#define OSTicksToNanoseconds(ticks)  ((((OSTime)(ticks)) * 8000) / (OS_TIMER_CLOCK / 125000))
#define OSNanosecondsToTicks(nsec)   ((((OSTime)(nsec)) * (OS_TIMER_CLOCK / 125000)) / 8000)

// Custom
#define OSTicksToSeconds(ticks) (((OSTime)(ticks)) / OS_TIMER_CLOCK)
#define OSTicksToMilliseconds(ticks) (((OSTime)(ticks)) / (OS_TIMER_CLOCK / 1000))
#define OSTicksToMicroseconds(ticks) (((OSTime)(ticks)) / (OS_TIMER_CLOCK / 1000000))
#define OSSecondsToTicks(sec) ((OSTime)(sec) * OS_TIMER_CLOCK)
#define OSMillisecondsToTicks(ms) ((OSTime)(ms) * (OS_TIMER_CLOCK / 1000))
#define OSMicrosecondsToTicks(us) ((OSTime)(us) * (OS_TIMER_CLOCK / 1000000))

#define OSDiffTick(tick1, tick0) ((s32)(tick1) - (s32)(tick0))

// Time-related getters.
OSTick OSGetTick();
OSTime OSGetTime();

void OSSleepTicks(OSTime ticks);

// Struct for 'calendar time'.
typedef struct OSCalendarTime {
	int sec;  // _00, secs after minute
	int min;  // _04, mins after hour
	int hour; // _08, hours since midnight
	int mday; // _0C, day of month
	int mon;  // _10, month since Jan
	int year; // _14, years since 0000
	int wday; // _18, days since Sunday
	int yday; // _1C, days since Jan 1
	int msec; // _20, millisecs after sec
	int usec; // _24, microsecs after millisec
} OSCalendarTime;

// Calendar time functions.
OSTime OSCalendarTimeToTicks(OSCalendarTime* timeDate);
void OSTicksToCalendarTime(OSTime ticks, OSCalendarTime* timeDate);

#ifdef __cplusplus
}
#endif

#endif