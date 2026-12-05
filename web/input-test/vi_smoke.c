#include <stdio.h>
#include <string.h>

#include "ultra64.h"
#include "web/port/os_thread_web.h"
#include "web/port/os_vi_web.h"

static OSThread sFrameThread;
static OSThread sEventThread;
static OSMesgQueue sFrameQueue;
static OSMesgQueue sEventQueue;
static OSMesg sFrameBuffer[2];
static OSMesg sEventBuffer[2];
static char sLog[8];
static s32 sLogCount;

static void Log(char value) {
    if (sLogCount < (s32)sizeof(sLog) - 1) {
        sLog[sLogCount++] = value;
        sLog[sLogCount] = '\0';
    }
}

static void FrameWaiter(void* argument) {
    OSMesg message = NULL;
    (void)argument;
    Log('A');
    if (osRecvMesg(&sFrameQueue, &message, OS_MESG_BLOCK) != 0 || (uintptr_t)message != 0x33) {
        Log('!');
        return;
    }
    Log('B');
}

static void EventWaiter(void* argument) {
    OSMesg message = NULL;
    (void)argument;
    Log('C');
    if (osRecvMesg(&sEventQueue, &message, OS_MESG_BLOCK) != 0 || (uintptr_t)message != 0x44) {
        Log('!');
        return;
    }
    Log('D');
}

int main(void) {
    WebOS_Init();
    osCreateMesgQueue(&sFrameQueue, sFrameBuffer, 2);
    osCreateMesgQueue(&sEventQueue, sEventBuffer, 2);
    osViSetEvent(&sFrameQueue, (OSMesg)(uintptr_t)0x33, 2);
    osSetEventMesg(OS_EVENT_SI, &sEventQueue, (OSMesg)(uintptr_t)0x44);
    osCreateThread(&sFrameThread, 21, FrameWaiter, NULL, NULL, 20);
    osCreateThread(&sEventThread, 22, EventWaiter, NULL, NULL, 10);
    osStartThread(&sFrameThread);
    osStartThread(&sEventThread);
    WebThread_Pump();
    if (strcmp(sLog, "AC") != 0) {
        printf("WAIT:%s\n", sLog);
        return 1;
    }
    WebOS_OnFrame();
    if (strcmp(sLog, "AC") != 0) {
        printf("EARLY:%s\n", sLog);
        return 2;
    }
    WebOS_OnFrame();
    if (strcmp(sLog, "ACB") != 0) {
        printf("FRAME:%s\n", sLog);
        return 3;
    }
    if (WebOS_PostEvent(OS_EVENT_SI) != 0 || strcmp(sLog, "ACBD") != 0) {
        printf("EVENT:%s\n", sLog);
        return 4;
    }
    printf("VI_EVENT_LOG:%s\n", sLog);
    printf("VI_TIME:%d\n", WebOS_TimeLow());
    puts("PASS: browser VI retrace and OS event messages wake blocked libultra threads");
    return 0;
}
