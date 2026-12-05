#include <stdio.h>
#include <string.h>

#include "ultra64.h"
#include "web/port/os_thread_web.h"

static OSThread sReceiverThread;
static OSThread sSenderThread;
static OSThread sBlockedSenderThread;
static OSThread sDrainingReceiverThread;
static OSMesgQueue sQueue;
static OSMesg sQueueBuffer[1];
static char sLog[16];
static s32 sLogCount;

static void Log(char value) {
    if (sLogCount < (s32)sizeof(sLog) - 1) {
        sLog[sLogCount++] = value;
        sLog[sLogCount] = '\0';
    }
}

static void Receiver(void* argument) {
    OSMesg message = NULL;
    (void)argument;

    Log('A');
    if (osRecvMesg(&sQueue, &message, OS_MESG_BLOCK) != 0 || (uintptr_t)message != 0x55) {
        Log('!');
        return;
    }
    Log('C');
}

static void Sender(void* argument) {
    (void)argument;

    Log('B');
    if (osSendMesg(&sQueue, (OSMesg)(uintptr_t)0x55, OS_MESG_BLOCK) != 0) {
        Log('!');
        return;
    }
    Log('D');
}

static void BlockedSender(void* argument) {
    (void)argument;

    Log('E');
    if (osSendMesg(&sQueue, (OSMesg)(uintptr_t)0x22, OS_MESG_BLOCK) != 0) {
        Log('!');
        return;
    }
    Log('G');
}

static void DrainingReceiver(void* argument) {
    OSMesg message = NULL;
    (void)argument;

    Log('F');
    if (osRecvMesg(&sQueue, &message, OS_MESG_BLOCK) != 0 || (uintptr_t)message != 0x11) {
        Log('!');
        return;
    }
    if (osRecvMesg(&sQueue, &message, OS_MESG_BLOCK) != 0 || (uintptr_t)message != 0x22) {
        Log('!');
        return;
    }
    Log('H');
}

int main(void) {
    WebThread_Init();

    osCreateMesgQueue(&sQueue, sQueueBuffer, 1);
    osCreateThread(&sReceiverThread, 1, Receiver, NULL, NULL, 20);
    osCreateThread(&sSenderThread, 2, Sender, NULL, NULL, 10);
    osStartThread(&sReceiverThread);
    osStartThread(&sSenderThread);
    WebThread_Pump();

    if (strcmp(sLog, "ABCD") != 0) {
        printf("THREAD_RECEIVE:%s\n", sLog);
        return 1;
    }
    printf("THREAD_RECEIVE:%s\n", sLog);

    sLogCount = 0;
    sLog[0] = '\0';
    osCreateMesgQueue(&sQueue, sQueueBuffer, 1);
    if (osSendMesg(&sQueue, (OSMesg)(uintptr_t)0x11, OS_MESG_NOBLOCK) != 0) {
        return 2;
    }
    osCreateThread(&sBlockedSenderThread, 3, BlockedSender, NULL, NULL, 20);
    osCreateThread(&sDrainingReceiverThread, 4, DrainingReceiver, NULL, NULL, 10);
    osStartThread(&sBlockedSenderThread);
    osStartThread(&sDrainingReceiverThread);
    WebThread_Pump();

    if (strcmp(sLog, "EFGH") != 0) {
        printf("THREAD_SEND:%s\n", sLog);
        return 3;
    }
    printf("THREAD_SEND:%s\n", sLog);
    puts("PASS: Web OSThread fibers block, wake and resume through original libultra message queues");
    return 0;
}
