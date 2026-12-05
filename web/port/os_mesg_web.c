#include "ultra64.h"

/*
 * Initial single-threaded browser message queues.
 *
 * FIFO, front insertion and nonblocking full/empty results are implemented.
 * A blocking send/receive is deliberately rejected until the OSThread fiber
 * scheduler is integrated; spinning or sleeping inside the browser event loop
 * would deadlock or lose the caller's continuation.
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
    if (mq->validCount >= mq->msgCount) {
        (void)flag;
        return -1;
    }

    mq->msg[(mq->first + mq->validCount) % mq->msgCount] = msg;
    mq->validCount++;
    return 0;
}

s32 osRecvMesg(OSMesgQueue* mq, OSMesg* msg, s32 flag) {
    if (mq == NULL || mq->msg == NULL || mq->msgCount <= 0) {
        return -1;
    }
    if (mq->validCount <= 0) {
        (void)flag;
        return -1;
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
    if (mq->validCount >= mq->msgCount) {
        (void)flag;
        return -1;
    }

    mq->first = (mq->first + mq->msgCount - 1) % mq->msgCount;
    mq->msg[mq->first] = msg;
    mq->validCount++;
    return 0;
}
