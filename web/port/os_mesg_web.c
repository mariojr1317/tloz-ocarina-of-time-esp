#include "ultra64.h"
#include "web/port/os_thread_web.h"

/*
 * Browser message queues retain the libultra FIFO, jam and blocking semantics.
 * A blocked sender/receiver is enqueued on the corresponding OSThread wait
 * queue, then its fiber yields to the browser scheduler until osStartThread
 * wakes it.
 */

void osCreateMesgQueue(OSMesgQueue* mq, OSMesg* msg, s32 count) {
    if (mq == NULL) {
        return;
    }

    mq->mtqueue = (OSThread*)&__osThreadTail;
    mq->fullqueue = (OSThread*)&__osThreadTail;
    mq->validCount = 0;
    mq->first = 0;
    mq->msgCount = (count > 0) ? count : 0;
    mq->msg = msg;
}

s32 osSendMesg(OSMesgQueue* mq, OSMesg msg, s32 flag) {
    u32 index;

    if (mq == NULL || mq->msg == NULL || mq->msgCount <= 0) {
        return -1;
    }

    while (MQ_IS_FULL(mq)) {
        if (flag == OS_MESG_NOBLOCK || __osRunningThread == NULL) {
            return -1;
        }

        __osRunningThread->state = OS_STATE_WAITING;
        __osEnqueueThread(&mq->fullqueue, __osRunningThread);
        WebThread_YieldCurrent();
    }

    index = (mq->first + mq->validCount) % mq->msgCount;
    mq->msg[index] = msg;
    mq->validCount++;

    if (mq->mtqueue != NULL && mq->mtqueue->next != NULL) {
        osStartThread(__osPopThread(&mq->mtqueue));
    }

    return 0;
}

s32 osRecvMesg(OSMesgQueue* mq, OSMesg* msg, s32 flag) {
    if (mq == NULL || mq->msg == NULL || mq->msgCount <= 0) {
        return -1;
    }

    while (MQ_IS_EMPTY(mq)) {
        if (flag == OS_MESG_NOBLOCK || __osRunningThread == NULL) {
            return -1;
        }

        __osRunningThread->state = OS_STATE_WAITING;
        __osEnqueueThread(&mq->mtqueue, __osRunningThread);
        WebThread_YieldCurrent();
    }

    if (msg != NULL) {
        *msg = mq->msg[mq->first];
    }

    mq->first = (mq->first + 1) % mq->msgCount;
    mq->validCount--;

    if (mq->fullqueue != NULL && mq->fullqueue->next != NULL) {
        osStartThread(__osPopThread(&mq->fullqueue));
    }

    return 0;
}

s32 osJamMesg(OSMesgQueue* mq, OSMesg msg, s32 flag) {
    if (mq == NULL || mq->msg == NULL || mq->msgCount <= 0) {
        return -1;
    }

    while (MQ_IS_FULL(mq)) {
        if (flag == OS_MESG_NOBLOCK || __osRunningThread == NULL) {
            return -1;
        }

        __osRunningThread->state = OS_STATE_WAITING;
        __osEnqueueThread(&mq->fullqueue, __osRunningThread);
        WebThread_YieldCurrent();
    }

    mq->first = (mq->first + mq->msgCount - 1) % mq->msgCount;
    mq->msg[mq->first] = msg;
    mq->validCount++;

    if (mq->mtqueue != NULL && mq->mtqueue->next != NULL) {
        osStartThread(__osPopThread(&mq->mtqueue));
    }

    return 0;
}
