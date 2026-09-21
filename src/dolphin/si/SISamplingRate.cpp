#include <dolphin/si.h>

static u32 SamplingRate = 0;

void SISetSamplingRate(u32 msec) {
    if (msec > 11) {
        msec = 11;
    }

    SamplingRate = msec;
}

void SIRefreshSamplingRate(void) {
    SISetSamplingRate(SamplingRate);
}

#if DEBUG
void __SITestSamplingRate(u32 tvmode) {
    (void)tvmode;
}
#endif
