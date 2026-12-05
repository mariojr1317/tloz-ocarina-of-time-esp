#include <stdio.h>
#include <stdint.h>
#include "ultra64.h"
#include "web/port/os_thread_web.h"
static OSThread reader, writer;
static OSMesg queueBuffer[1];
static OSMesgQueue queue;
static char order[8];
static int orderCount;
static void logChar(char value) { if (orderCount < (int)sizeof(order)) order[orderCount++] = value; }
static void Reader(void* arg) {
    OSMesg message = NULL; (void)arg; logChar('A');
    if (osRecvMesg(&queue, &message, OS_MESG_BLOCK) != 0 || (uintptr_t)message != 0x5A ||
        osGetThreadId(NULL) != 1 || osGetThreadPri(NULL) != 20) logChar('X');
    else logChar('C');
    osStopThread(NULL);
}
static void Writer(void* arg) {
    (void)arg; logChar('B');
    if (osSendMesg(&queue, (OSMesg)(uintptr_t)0x5A, OS_MESG_BLOCK) != 0) logChar('Y');
    else logChar('D');
    osStopThread(NULL);
}
int main(void) {
    WebOsThreads_Init(); osCreateMesgQueue(&queue, queueBuffer, 1);
    osCreateThread(&reader, 1, Reader, NULL, NULL, 20);
    osCreateThread(&writer, 2, Writer, NULL, NULL, 10);
    osStartThread(&reader); osStartThread(&writer);
    order[orderCount] = '\0'; printf("THREAD_LOG:%s\n", order);
    return orderCount == 4 && order[0]=='A' && order[1]=='B' && order[2]=='C' && order[3]=='D' ? 0 : 1;
}
