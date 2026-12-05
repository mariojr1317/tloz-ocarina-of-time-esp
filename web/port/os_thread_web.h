#ifndef WEB_OS_THREAD_H
#define WEB_OS_THREAD_H
#include "ultra64.h"
#ifdef __cplusplus
extern "C" {
#endif
void WebOsThreads_Init(void);
void WebOsThreads_RunReady(void);
void WebOsThreads_RunMain(void (*entry)(void*), void* argument, OSId id, OSPri priority);
s32 WebOsThread_BlockCurrent(OSThread** waitQueue);
void WebOsThread_WakeOne(OSThread** waitQueue);
void WebOsThread_MaybePreempt(void);
extern __OSThreadTail __osThreadTail;
extern OSThread* __osRunQueue;
extern OSThread* __osActiveQueue;
extern OSThread* __osRunningThread;
extern OSThread* __osFaultedThread;
#ifdef __cplusplus
}
#endif
#endif
