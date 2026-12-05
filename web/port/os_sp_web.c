#include <stddef.h>
#include <string.h>

#include "ultra64.h"
#include "web/port/os_sp_web.h"
#include "web/port/os_vi_web.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define WEB_SP_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define WEB_SP_EXPORT
#endif

#define WEB_SP_OUTPUT_CAPACITY 131072

static OSTask* sLoadedTask;
static WebRspVertex sLastVertices[WEB_SP_OUTPUT_CAPACITY];
static s32 sLastResult;
static s32 sLastVertexCount;
static s32 sLastUnsupportedCount;
static u32 sSpStatus;

void osSpTaskLoad(OSTask* task) {
    sLoadedTask = task;
}

void osSpTaskStartGo(OSTask* task) {
    WebRspDiagnostics diagnostics;

    if (task == NULL) {
        task = sLoadedTask;
    }
    if (task == NULL) {
        sLastResult = -1;
        return;
    }

    sLoadedTask = task;
    sLastResult = 0;
    sLastVertexCount = 0;
    sLastUnsupportedCount = 0;
    sSpStatus = 0;

    if (task->t.type == M_GFXTASK && task->t.data_ptr != NULL && task->t.data_size >= sizeof(Gfx)) {
        sLastResult = WebRsp_RunDisplayList((const Gfx*)task->t.data_ptr, sLastVertices,
                                            WEB_SP_OUTPUT_CAPACITY, &sLastUnsupportedCount);
        if (sLastResult >= 0) {
            sLastVertexCount = sLastResult;
        }
        WebRsp_GetLastDiagnostics(&diagnostics);
    }

    sSpStatus = SP_STATUS_HALT | SP_STATUS_BROKE | SP_STATUS_TASKDONE;
    (void)WebOS_PostEvent(OS_EVENT_SP);
    if (task->t.type == M_GFXTASK && task->t.data_ptr != NULL) {
        WebRsp_GetLastDiagnostics(&diagnostics);
        if (diagnostics.hasRdpFullSync) {
            (void)WebOS_PostEvent(OS_EVENT_DP);
        }
    }
}

void osSpTaskYield(void) {
    /* The web backend completes display-list work cooperatively within one fiber turn. */
}

OSYieldResult osSpTaskYielded(OSTask* task) {
    (void)task;
    return 0;
}

u32 __osSpGetStatus(void) {
    return sSpStatus;
}

void __osSpSetStatus(u32 status) {
    sSpStatus = status;
}

s32 __osSpSetPc(void* pc) {
    (void)pc;
    return 0;
}

u32 osDpGetStatus(void) {
    return 0;
}

void osDpSetStatus(u32 status) {
    (void)status;
}

WEB_SP_EXPORT s32 WebSp_GetLastResult(void) {
    return sLastResult;
}

WEB_SP_EXPORT s32 WebSp_GetLastVertexCount(void) {
    return sLastVertexCount;
}

WEB_SP_EXPORT s32 WebSp_GetLastUnsupportedCount(void) {
    return sLastUnsupportedCount;
}

WEB_SP_EXPORT uintptr_t WebSp_GetLastVertices(void) {
    return (uintptr_t)sLastVertices;
}
