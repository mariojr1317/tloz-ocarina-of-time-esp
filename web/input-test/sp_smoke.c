#include <stdio.h>
#include <string.h>

#include "ultra64.h"
#include "ultra64/gbi.h"
#include "web/port/os_thread_web.h"
#include "web/port/os_vi_web.h"
#include "web/port/os_sp_web.h"
#include "web/port/rsp_gbi_web.h"

static Vtx sVertices[3] = {
    { .v = { { -500, -500, 0 }, 0, { 0, 0 }, { 255, 0, 0, 255 } } },
    { .v = { { 500, -500, 0 }, 0, { 0, 0 }, { 0, 255, 0, 255 } } },
    { .v = { { 0, 500, 0 }, 0, { 0, 0 }, { 0, 0, 255, 255 } } },
};

static Gfx sDisplayList[] = {
    gsSPVertex(sVertices, 3, 0),
    gsSP1Triangle(0, 1, 2, 0),
    gsDPFullSync(),
    gsSPEndDisplayList(),
};

static Lights1 sLighting;
static Vtx sLitVertices[3] = {
    { .v = { { -500, -500, 0 }, 0, { 0, 0 }, { 0, 0, 127, 255 } } },
    { .v = { { 500, -500, 0 }, 0, { 0, 0 }, { 0, 0, 127, 255 } } },
    { .v = { { 0, 500, 0 }, 0, { 0, 0 }, { 0, 0, 127, 255 } } },
};
static Gfx sLightingDisplayList[] = {
    gsSPSetLights1(sLighting),
    gsSPSetGeometryMode(G_LIGHTING),
    gsSPVertex(sLitVertices, 3, 0),
    gsSP1Triangle(0, 1, 2, 0),
    gsDPFullSync(),
    gsSPEndDisplayList(),
};

static OSTask sTask;
static OSThread sSpThread;
static OSThread sDpThread;
static OSMesgQueue sSpQueue;
static OSMesgQueue sDpQueue;
static OSMesg sSpMessages[2];
static OSMesg sDpMessages[2];
static char sLog[8];
static s32 sLogCount;

static void Log(char value) {
    if (sLogCount < (s32)sizeof(sLog) - 1) {
        sLog[sLogCount++] = value;
        sLog[sLogCount] = '\0';
    }
}

static void SpWaiter(void* argument) {
    OSMesg message = NULL;
    (void)argument;
    Log('S');
    if (osRecvMesg(&sSpQueue, &message, OS_MESG_BLOCK) != 0 || (uintptr_t)message != 0x51) {
        Log('!');
        return;
    }
    Log('s');
}

static void DpWaiter(void* argument) {
    OSMesg message = NULL;
    (void)argument;
    Log('D');
    if (osRecvMesg(&sDpQueue, &message, OS_MESG_BLOCK) != 0 || (uintptr_t)message != 0xD1) {
        Log('!');
        return;
    }
    Log('d');
}

int main(void) {
    WebOS_Init();
    osCreateMesgQueue(&sSpQueue, sSpMessages, 2);
    osCreateMesgQueue(&sDpQueue, sDpMessages, 2);
    osSetEventMesg(OS_EVENT_SP, &sSpQueue, (OSMesg)(uintptr_t)0x51);
    osSetEventMesg(OS_EVENT_DP, &sDpQueue, (OSMesg)(uintptr_t)0xD1);
    osCreateThread(&sSpThread, 31, SpWaiter, NULL, NULL, 20);
    osCreateThread(&sDpThread, 32, DpWaiter, NULL, NULL, 10);
    osStartThread(&sSpThread);
    osStartThread(&sDpThread);
    WebThread_Pump();
    if (strcmp(sLog, "SD") != 0) {
        printf("WAIT:%s\n", sLog);
        return 1;
    }

    memset(&sTask, 0, sizeof(sTask));
    sTask.t.type = M_GFXTASK;
    sTask.t.data_ptr = (u64*)sDisplayList;
    sTask.t.data_size = sizeof(sDisplayList);
    osSpTaskLoad(&sTask);
    osSpTaskStartGo(&sTask);

    if (strcmp(sLog, "SDsd") != 0) {
        printf("TASK_EVENTS:%s\n", sLog);
        return 2;
    }
    if (WebSp_GetLastResult() != 3 || WebSp_GetLastVertexCount() != 3) {
        printf("RSP_RESULT:%d/%d\n", WebSp_GetLastResult(), WebSp_GetLastVertexCount());
        return 3;
    }
    if (WebSp_GetLastUnsupportedCount() != 0) {
        printf("RSP_UNSUPPORTED:%d\n", WebSp_GetLastUnsupportedCount());
        return 4;
    }
    if (sDisplayList[2].words.w0 >> 24 != G_RDPFULLSYNC) {
        return 5;
    }
    printf("SP_RSP_LOG:%s\n", sLog);

    memset(&sLighting, 0, sizeof(sLighting));
    sLighting.a.l.col[0] = 16;
    sLighting.a.l.col[1] = 16;
    sLighting.a.l.col[2] = 16;
    sLighting.l[0].l.col[0] = 64;
    sLighting.l[0].l.col[1] = 32;
    sLighting.l[0].l.col[2] = 16;
    sLighting.l[0].l.dir[2] = 127;

    sTask.t.data_ptr = (u64*)sLightingDisplayList;
    sTask.t.data_size = sizeof(sLightingDisplayList);
    osSpTaskStartGo(&sTask);
    if (WebSp_GetLastResult() != 3 || WebSp_GetLastUnsupportedCount() != 0) {
        printf("LIGHTING_RESULT:%d/%d\n", WebSp_GetLastResult(), WebSp_GetLastUnsupportedCount());
        return 6;
    }

    {
        const WebRspVertex* vertices = (const WebRspVertex*)WebSp_GetLastVertices();
        if (vertices == NULL || vertices[0].r < 0.30f || vertices[0].r > 0.33f ||
            vertices[0].g < 0.18f || vertices[0].g > 0.20f ||
            vertices[0].b < 0.12f || vertices[0].b > 0.14f) {
            printf("LIGHTING_COLOR:%f,%f,%f\n", vertices[0].r, vertices[0].g, vertices[0].b);
            return 7;
        }
    }

    puts("PASS: original F3DEX2 directional and ambient lighting commands");
    puts("PASS: original scheduler SP/DP events are driven by WebAssembly GBI display-list execution");
    return 0;
}
