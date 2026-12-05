#include "ultra64.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define QUEUE_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define QUEUE_EXPORT
#endif

static OSMesg sMessages[2];
static OSMesgQueue sQueue;
static OSMesg sReceived;

QUEUE_EXPORT void WebQueue_Init(void) {
    osCreateMesgQueue(&sQueue, sMessages, 2);
    sReceived = NULL;
}

QUEUE_EXPORT int WebQueue_Send(int value, int flag) {
    return osSendMesg(&sQueue, (OSMesg)(uintptr_t)value, flag);
}

QUEUE_EXPORT int WebQueue_Receive(int flag) {
    sReceived = NULL;
    return osRecvMesg(&sQueue, &sReceived, flag);
}

QUEUE_EXPORT int WebQueue_Jam(int value, int flag) {
    return osJamMesg(&sQueue, (OSMesg)(uintptr_t)value, flag);
}

QUEUE_EXPORT int WebQueue_LastReceived(void) {
    return (int)(uintptr_t)sReceived;
}

QUEUE_EXPORT int WebQueue_Count(void) {
    return sQueue.validCount;
}

QUEUE_EXPORT int WebQueue_BlockingReceive(void) {
    sReceived = NULL;
    return osRecvMesg(&sQueue, &sReceived, OS_MESG_BLOCK);
}

QUEUE_EXPORT int WebQueue_BlockingSend(int value) {
    return osSendMesg(&sQueue, (OSMesg)(uintptr_t)value, OS_MESG_BLOCK);
}
