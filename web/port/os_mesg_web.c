#include <stddef.h>

#include "ultra64.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define WEB_OS_YIELD() emscripten_sleep(1)
#else
#define WEB_OS_YIELD() ((void)0)
#endif

/*
 * Cooperative browser message queues.
 *
 * Unlike the console implementation, the browser does not switch OSThread
 * contexts here. Blocking waits yield through Asyncify and retry the queue
 * operation after the event loop runs. This is useful for event-driven
 * managers, but is not a replacement for the full libultra thread scheduler.
 */

void osCreateMesgQueue(OSMesgQueue* mq, OSMesg* msg, s32 count) {
    if (mq == NULL) {
        return;
    }

    mq->mtqueue = NULL;
    mq->fullqueue = NULL;
    mq->validCount = 0;
    mq->first = 0;
    mq->msgCount = (count > 0) ? count : 0;
    mq->msg = msg;
}

s32 osSendMesg(OSMesgQueue* mq, OSMesg msg, s32 flag) {
    if (mq == NULL || mq->msg == NULL || mq->msgCount <= 0) {
        return -1;
    }

    while (mq->validCount >= mq->msgCount) {
        if (flag != OS_MESG_BLOCK) {
            return -1;
        }
#ifdef __EMSCRIPTEN__
        WEB_OS_YIELD();
#else
        return -1;
#endif
    }

    mq->msg[(mq->first + mq->validCount) % mq->msgCount] = msg;
    mq->validCount++;
    return 0;
}

s32 osRecvMesg(OSMesgQueue* mq, OSMesg* msg, s32 flag) {
    if (mq == NULL || mq->msg == NULL || mq->msgCount <= 0) {
        return -1;
    }

    while (mq->validCount <= 0) {
        if (flag != OS_MESG_BLOCK) {
            return -1;
        }
#ifdef __EMSCRIPTEN__
        WEB_OS_YIELD();
#else
        return -1;
#endif
    }

    if (msg != NULL) {
        *msg = mq->msg[mq->first];
    }

    mq->first = (mq->first + 1) % mq->msgCount;
    mq->validCount--;
    return 0;
}

s32 osJamMesg(OSMesgQueue* mq, OSMesg msg, s32 flag) {
    if (mq == NULL || mq->msg == NULL || mq->msgCount <= 0) {
        return -1;
    }

    while (mq->validCount >= mq->msgCount) {
        if (flag != OS_MESG_BLOCK) {
            return -1;
        }
#ifdef __EMSCRIPTEN__
        WEB_OS_YIELD();
#else
        return -1;
#endif
    }

    mq->first = (mq->first + mq->msgCount - 1) % mq->msgCount;
    mq->msg[mq->first] = msg;
    mq->validCount++;
    return 0;
}
