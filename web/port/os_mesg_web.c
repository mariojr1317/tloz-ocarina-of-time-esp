#include "ultra64.h"
#include "web/port/os_thread_web.h"
void osCreateMesgQueue(OSMesgQueue* mq, OSMesg* msg, s32 count) {
    if (!mq) return;
    mq->mtqueue = NULL; mq->fullqueue = NULL; mq->validCount = 0; mq->first = 0;
    mq->msgCount = count > 0 ? count : 0; mq->msg = msg;
}
s32 osSendMesg(OSMesgQueue* mq, OSMesg msg, s32 flag) {
    if (!mq || !mq->msg || mq->msgCount <= 0) return -1;
    while (mq->validCount >= mq->msgCount)
        if (flag != OS_MESG_BLOCK || WebOsThread_BlockCurrent((OSThread**)&mq->fullqueue) != 0) return -1;
    mq->msg[(mq->first + mq->validCount) % mq->msgCount] = msg; mq->validCount++;
    WebOsThread_WakeOne((OSThread**)&mq->mtqueue); WebOsThread_MaybePreempt(); return 0;
}
s32 osRecvMesg(OSMesgQueue* mq, OSMesg* msg, s32 flag) {
    if (!mq || !mq->msg || mq->msgCount <= 0) return -1;
    while (mq->validCount <= 0)
        if (flag != OS_MESG_BLOCK || WebOsThread_BlockCurrent((OSThread**)&mq->mtqueue) != 0) return -1;
    if (msg) *msg = mq->msg[mq->first];
    mq->first = (mq->first + 1) % mq->msgCount; mq->validCount--;
    WebOsThread_WakeOne((OSThread**)&mq->fullqueue); WebOsThread_MaybePreempt(); return 0;
}
s32 osJamMesg(OSMesgQueue* mq, OSMesg msg, s32 flag) {
    if (!mq || !mq->msg || mq->msgCount <= 0) return -1;
    while (mq->validCount >= mq->msgCount)
        if (flag != OS_MESG_BLOCK || WebOsThread_BlockCurrent((OSThread**)&mq->fullqueue) != 0) return -1;
    mq->first = (mq->first + mq->msgCount - 1) % mq->msgCount; mq->msg[mq->first] = msg; mq->validCount++;
    WebOsThread_WakeOne((OSThread**)&mq->mtqueue); WebOsThread_MaybePreempt(); return 0;
}
