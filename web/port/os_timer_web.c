#include <stddef.h>
#include <string.h>

#include "ultra64.h"
#include "web/port/os_thread_web.h"

#define WEB_OS_TIMER_COUNT 64

typedef struct WebOSTimerSlot {
    OSTimer* timer;
    OSTime deadline;
    u8 active;
} WebOSTimerSlot;

static WebOSTimerSlot sTimers[WEB_OS_TIMER_COUNT];
static OSIntMask sWebInterruptMask = OS_IM_ALL;

static WebOSTimerSlot* WebOS_TimerFind(OSTimer* timer) {
    s32 i;

    for (i = 0; i < WEB_OS_TIMER_COUNT; i++) {
        if (sTimers[i].active && sTimers[i].timer == timer) {
            return &sTimers[i];
        }
    }
    return NULL;
}

static WebOSTimerSlot* WebOS_TimerAllocate(OSTimer* timer) {
    s32 i;

    for (i = 0; i < WEB_OS_TIMER_COUNT; i++) {
        if (!sTimers[i].active) {
            sTimers[i].timer = timer;
            sTimers[i].active = true;
            return &sTimers[i];
        }
    }
    return NULL;
}

s32 osSetTimer(OSTimer* timer, OSTime countdown, OSTime interval, OSMesgQueue* mq, OSMesg msg) {
    WebOSTimerSlot* slot;
    OSTime delay;

    if (timer == NULL || mq == NULL) {
        return -1;
    }

    slot = WebOS_TimerFind(timer);
    if (slot == NULL) {
        slot = WebOS_TimerAllocate(timer);
    }
    if (slot == NULL) {
        return -1;
    }

    delay = (countdown != 0) ? countdown : interval;
    timer->interval = interval;
    timer->value = delay;
    timer->mq = mq;
    timer->msg = msg;

    /* Non-NULL links preserve the original osStopTimer active/inactive contract. */
    timer->next = timer;
    timer->prev = timer;
    slot->deadline = osGetTime() + delay;
    return 0;
}

s32 osStopTimer(OSTimer* timer) {
    WebOSTimerSlot* slot;

    if (timer == NULL) {
        return -1;
    }

    slot = WebOS_TimerFind(timer);
    if (slot == NULL) {
        return -1;
    }

    memset(slot, 0, sizeof(*slot));
    timer->next = NULL;
    timer->prev = NULL;
    return 0;
}

void WebOS_TimerPump(void) {
    OSTime now = osGetTime();
    s32 i;

    for (i = 0; i < WEB_OS_TIMER_COUNT; i++) {
        WebOSTimerSlot* slot = &sTimers[i];
        OSTimer* timer;

        if (!slot->active || slot->deadline > now) {
            continue;
        }

        timer = slot->timer;
        if (timer == NULL || timer->mq == NULL) {
            memset(slot, 0, sizeof(*slot));
            continue;
        }

        (void)osSendMesg(timer->mq, timer->msg, OS_MESG_NOBLOCK);

        if (timer->interval != 0) {
            slot->deadline = now + timer->interval;
            timer->value = timer->interval;
        } else {
            memset(slot, 0, sizeof(*slot));
            timer->next = NULL;
            timer->prev = NULL;
        }
    }
    WebThread_Pump();
}

/*
 * Browser callbacks and game fibers execute serially on one JavaScript thread.
 * There is no hardware interrupt state to mask; retain the API's saved-mask
 * semantics for original critical-section code.
 */
OSIntMask osGetIntMask(void) {
    return sWebInterruptMask;
}

OSIntMask osSetIntMask(OSIntMask mask) {
    OSIntMask previous = sWebInterruptMask;
    sWebInterruptMask = mask;
    return previous;
}

/* Browsers have no N64 Pre-NMI shutdown hook. */
s32 osAfterPreNMI(void) {
    return 0;
}

/* WebAssembly linear memory is coherent; there is no data cache to flush. */
void osWritebackDCacheAll(void) {
}
