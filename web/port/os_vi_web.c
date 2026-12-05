#include <string.h>

#include "ultra64.h"
#include "ultra64/viint.h"
#include "web/port/os_thread_web.h"
#include "web/port/os_vi_web.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define WEB_OS_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define WEB_OS_EXPORT
#endif

#define WEB_OS_EVENT_COUNT 32
#define WEB_OS_CLOCK_RATE 46875000ULL

typedef struct WebOSEventTarget {
    OSMesgQueue* queue;
    OSMesg message;
} WebOSEventTarget;

static WebOSEventTarget sEventTargets[WEB_OS_EVENT_COUNT];
static OSViContext sViContexts[2];
static OSMesgQueue* sRetraceQueue;
static OSMesg sRetraceMessage;
static u32 sRetraceInterval = 1;
static u32 sRetraceCounter;
static u64 sTimeOffset;
static void* sCurrentFrameBuffer;
static void* sNextFrameBuffer;
static s32 sWebOSInitialized;

extern void WebOS_TimerPump(void);
static u32 sViBlack;
static u32 sViFeatures;

OSViContext* __osViCurr;
OSViContext* __osViNext;
u32 __additional_scanline;
u64 osClockRate = WEB_OS_CLOCK_RATE;
u32 osMemSize = 16 * 1024 * 1024;
s32 osTvType = OS_TV_NTSC;
s32 osRomType;
void* osRomBase;
s32 osResetType;
s32 osCicId;
s32 osVersion;
s32 osAppNMIBuffer[0x10];

static OSTime WebOS_Now(void) {
#ifdef __EMSCRIPTEN__
    double milliseconds = emscripten_get_now();
    return (OSTime)(milliseconds * (double)(WEB_OS_CLOCK_RATE / 1000ULL)) + sTimeOffset;
#else
    return sTimeOffset;
#endif
}

void WebOS_Init(void) {
    if (sWebOSInitialized) {
        return;
    }
    memset(sEventTargets, 0, sizeof(sEventTargets));
    memset(sViContexts, 0, sizeof(sViContexts));
    __osViCurr = &sViContexts[0];
    __osViNext = &sViContexts[1];
    __osViCurr->retraceCount = 1;
    __osViNext->retraceCount = 1;
    sRetraceInterval = 1;
    sRetraceCounter = 0;
    sCurrentFrameBuffer = NULL;
    sNextFrameBuffer = NULL;
    sViBlack = 1;
    sViFeatures = 0;
    sWebOSInitialized = true;
    WebThread_Init();
}

void osCreateViManager(OSPri priority) {
    (void)priority;
    WebOS_Init();
}

void osSetEventMesg(OSEvent event, OSMesgQueue* queue, OSMesg message) {
    WebOS_Init();
    if (event >= WEB_OS_EVENT_COUNT) {
        return;
    }
    sEventTargets[event].queue = queue;
    sEventTargets[event].message = message;
}

s32 WebOS_PostEvent(OSEvent event) {
    WebOSEventTarget* target;
    s32 result;

    WebOS_Init();
    if (event >= WEB_OS_EVENT_COUNT) {
        return -1;
    }
    target = &sEventTargets[event];
    if (target->queue == NULL) {
        return -1;
    }
    result = osSendMesg(target->queue, target->message, OS_MESG_NOBLOCK);
    WebThread_Pump();
    return result;
}

void osViSetEvent(OSMesgQueue* queue, OSMesg message, u32 retraceCount) {
    WebOS_Init();
    sRetraceQueue = queue;
    sRetraceMessage = message;
    sRetraceInterval = (retraceCount == 0) ? 1 : retraceCount;
    sRetraceCounter = 0;
}

void WebOS_OnFrame(void) {
    WebOS_Init();
    sRetraceCounter++;
    if (sRetraceQueue != NULL && sRetraceCounter >= sRetraceInterval) {
        sRetraceCounter = 0;
        (void)osSendMesg(sRetraceQueue, sRetraceMessage, OS_MESG_NOBLOCK);
    }
    if (sNextFrameBuffer != NULL) {
        sCurrentFrameBuffer = sNextFrameBuffer;
    }
    if (__osViCurr != NULL && __osViNext != NULL) {
        *__osViCurr = *__osViNext;
        __osViNext->framep = sNextFrameBuffer;
    }
    WebOS_TimerPump();
    WebThread_Pump();
}

OSTime osGetTime(void) {
    WebOS_Init();
    return WebOS_Now();
}

void osSetTime(OSTime time) {
    WebOS_Init();
    sTimeOffset = time - WebOS_Now();
}

u32 osGetCount(void) {
    return (u32)osGetTime();
}

void osViSetMode(OSViMode* mode) {
    WebOS_Init();
    if (__osViNext != NULL) {
        __osViNext->modep = mode;
        __osViNext->state |= VI_STATE_MODE_SET;
    }
}

void osViSetSpecialFeatures(u32 feature) {
    sViFeatures |= feature;
    if (__osViNext != NULL) {
        __osViNext->features = sViFeatures;
    }
}

void osViBlack(u8 active) {
    sViBlack = active != 0;
    if (__osViNext != NULL) {
        if (sViBlack) {
            __osViNext->state |= VI_STATE_BLACK;
        } else {
            __osViNext->state &= (u16)~VI_STATE_BLACK;
        }
    }
}

void osViSwapBuffer(void* frameBuffer) {
    WebOS_Init();
    sNextFrameBuffer = frameBuffer;
    if (__osViNext != NULL) {
        __osViNext->framep = frameBuffer;
        __osViNext->state |= VI_STATE_BUFFER_SET;
    }
}

void* osViGetCurrentFramebuffer(void) {
    return sCurrentFrameBuffer;
}

void* osViGetNextFramebuffer(void) {
    return sNextFrameBuffer;
}

OSViContext* __osViGetCurrentContext(void) {
    WebOS_Init();
    return __osViCurr;
}

void osViSetXScale(f32 scale) {
    WebOS_Init();
    __osViNext->x.factor = scale;
    __osViNext->state |= VI_STATE_XSCALE_SET;
}

void osViSetYScale(f32 scale) {
    WebOS_Init();
    __osViNext->y.factor = scale;
    __osViNext->state |= VI_STATE_YSCALE_FACTOR_SET;
}

void osViExtendVStart(u32 value) {
    (void)value;
}

WEB_OS_EXPORT void WebOS_Frame(void) {
    WebOS_OnFrame();
}

WEB_OS_EXPORT s32 WebOS_TimeLow(void) {
    return (s32)(u32)osGetTime();
}

WEB_OS_EXPORT s32 WebOS_CurrentRetraceCount(void) {
    return (s32)sRetraceCounter;
}

WEB_OS_EXPORT s32 WebOS_Black(void) {
    return (s32)sViBlack;
}

WEB_OS_EXPORT s32 WebOS_ViFeatures(void) {
    return (s32)sViFeatures;
}
