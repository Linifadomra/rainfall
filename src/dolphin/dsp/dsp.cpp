#include "dolphin/types.h"
#include "dolphin/dsp.h"

static bool g_dspInitialized = false;
static bool g_dspRunning = false;
static u32 g_dspMailbox = 0xDCD10001;

extern "C" {

void DSPInit(void) {
    g_dspInitialized = true;
}

BOOL DSPCheckInit(void) {
    return g_dspInitialized ? TRUE : FALSE;
}

void DSPReset(void) {
    g_dspInitialized = false;
    g_dspRunning = false;
}

void DSPHalt(void) {
    g_dspRunning = false;
}

void DSPUnhalt(void) {
    g_dspRunning = true;
}

u32 DSPGetDMAStatus(void) {
    return 0;
}

u32 DSPCheckMailToDSP(void) {
    return 0;
}

u32 DSPCheckMailFromDSP(void) {
    return 1;
}

u32 DSPReadCPUToDSPMbox(void) {
    return 0;
}

u32 DSPReadMailFromDSP(void) {
    return g_dspMailbox;
}

void DSPSendMailToDSP(u32 mail) {
    if (mail == 0xCDD10001) {
        g_dspMailbox = 0xDCD10001;
    } else if (mail == 0xCDD10003) {
        g_dspMailbox = 0xDCD10003;
    }
}

void DSPAssertInt(void) {
}

DSPTaskInfo* DSPAddTask(DSPTaskInfo* task) {
    if (task && task->init_cb) {
        task->state = 1;
    }
    return task;
}

DSPTaskInfo* DSPCancelTask(DSPTaskInfo* task) {
    if (task) {
        task->state = 3;
    }
    return task;
}

DSPTaskInfo* DSPAssertTask(DSPTaskInfo* task) {
    return task;
}

DSPTaskInfo* __DSPGetCurrentTask(void) {
    return NULL;
}

DSPTaskInfo* DSP_prior_task = NULL;
DSPTaskInfo* __DSP_first_task = NULL;
DSPTaskInfo* __DSP_curr_task = NULL;

void DSPAddPriorTask(DSPTaskInfo* task) {
    if (DSP_prior_task != NULL) {
        return;
    }
    DSP_prior_task = task;
    task->state    = DSP_TASK_STATE_INIT;
    task->flags    = DSP_TASK_FLAG_ATTACHED;
    __DSP_boot_task(task);
}

static bool g_dspPriorRunning = true;

BOOL Dsp_Running_Check(void) {
    return g_dspPriorRunning ? TRUE : FALSE;
}

void Dsp_Running_Start(void) {
    g_dspPriorRunning = true;
}

void DsyncFrame2(u32 p1, u32 p2, u32 p3) {
    (void)p1; (void)p2; (void)p3;
}

void __DSP_insert_task(DSPTaskInfo* task) {
    task->next = __DSP_first_task;
    task->prev = NULL;
    if (__DSP_first_task) {
        __DSP_first_task->prev = task;
    }
    __DSP_first_task = task;
}

void __DSP_boot_task(DSPTaskInfo* task) {
    DSP_prior_task = task;
    __DSP_curr_task = task;
    task->state = 1;

    if (task->init_cb) {
    }
    g_dspMailbox = 0xDCD10000;
}

void __DSP_exec_task(DSPTaskInfo* curr, DSPTaskInfo* next) {
    (void)curr;
    (void)next;
}

void __DSP_remove_task(DSPTaskInfo* task) {
    if (task->prev) {
        task->prev->next = task->next;
    } else {
        __DSP_first_task = task->next;
    }
    if (task->next) {
        task->next->prev = task->prev;
    }
}

}
