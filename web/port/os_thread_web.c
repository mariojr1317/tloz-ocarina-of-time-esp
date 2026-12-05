#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <emscripten/fiber.h>
#include "ultra64.h"
#include "web/port/os_thread_web.h"

#define WEB_OS_MAX_THREADS 48
#define WEB_OS_C_STACK_SIZE (96U * 1024U)
#define WEB_OS_ASYNCIFY_STACK_SIZE (64U * 1024U)

typedef struct WebOsThreadControl {
    OSThread* thread;
    void (*entry)(void*);
    void* argument;
    emscripten_fiber_t fiber;
    uint8_t* cStack;
    uint8_t* asyncifyStack;
    s32 inUse;
} WebOsThreadControl;

__OSThreadTail __osThreadTail = { NULL, OS_PRIORITY_THREADTAIL };
OSThread* __osRunQueue = (OSThread*)&__osThreadTail;
OSThread* __osActiveQueue = (OSThread*)&__osThreadTail;
OSThread* __osRunningThread = NULL;
OSThread* __osFaultedThread = NULL;

static WebOsThreadControl sControls[WEB_OS_MAX_THREADS];
static emscripten_fiber_t sHostFiber, sSchedulerFiber;
static _Alignas(16) uint8_t sHostAsyncify[WEB_OS_ASYNCIFY_STACK_SIZE];
static _Alignas(16) uint8_t sSchedulerCStack[WEB_OS_C_STACK_SIZE];
static _Alignas(16) uint8_t sSchedulerAsyncify[WEB_OS_ASYNCIFY_STACK_SIZE];
static OSThread sHostThread, sGameMainThread;
static s32 sInitialized, sSchedulerRunning;

static WebOsThreadControl* FindControl(OSThread* thread) {
    s32 i;
    for (i = 0; i < WEB_OS_MAX_THREADS; i++)
        if (sControls[i].inUse && sControls[i].thread == thread) return &sControls[i];
    return NULL;
}
static WebOsThreadControl* AllocateControl(OSThread* thread) {
    s32 i;
    for (i = 0; i < WEB_OS_MAX_THREADS; i++) {
        WebOsThreadControl* c = &sControls[i];
        if (!c->inUse) {
            memset(c, 0, sizeof(*c));
            c->thread = thread;
            c->cStack = (uint8_t*)malloc(WEB_OS_C_STACK_SIZE);
            c->asyncifyStack = (uint8_t*)malloc(WEB_OS_ASYNCIFY_STACK_SIZE);
            if (!c->cStack || !c->asyncifyStack) {
                free(c->cStack); free(c->asyncifyStack); memset(c, 0, sizeof(*c)); return NULL;
            }
            c->inUse = 1;
            return c;
        }
    }
    return NULL;
}
static void ReleaseControl(OSThread* thread) {
    WebOsThreadControl* c = FindControl(thread);
    if (c) {
        free(c->cStack); free(c->asyncifyStack); memset(c, 0, sizeof(*c));
    }
}
static OSThread* Peek(OSThread** queue) {
    OSThread* t = queue ? *queue : NULL;
    return (t && t != (OSThread*)&__osThreadTail) ? t : NULL;
}
void __osDequeueThread(OSThread** queue, OSThread* thread) {
    OSThread** p;
    if (!queue || !thread) return;
    p = queue;
    while (*p && *p != (OSThread*)&__osThreadTail) {
        if (*p == thread) {
            *p = thread->next; thread->next = NULL; thread->queue = NULL; return;
        }
        p = &(*p)->next;
    }
}
void __osEnqueueThread(OSThread** queue, OSThread* thread) {
    OSThread** p;
    OSThread* t;
    if (!queue || !thread) return;
    if (thread->queue) __osDequeueThread(thread->queue, thread);
    p = queue; t = *p;
    while (t && t != (OSThread*)&__osThreadTail && t->priority >= thread->priority) {
        p = &t->next; t = *p;
    }
    thread->next = t; thread->queue = queue; *p = thread;
}
OSThread* __osPopThread(OSThread** queue) {
    OSThread* t;
    if (!queue) return NULL;
    t = *queue;
    if (!t || t == (OSThread*)&__osThreadTail) return NULL;
    *queue = t->next; t->next = NULL; t->queue = NULL; return t;
}
static void YieldToScheduler(void) {
    WebOsThreadControl* c = FindControl(__osRunningThread);
    if (c) emscripten_fiber_swap(&c->fiber, &sSchedulerFiber);
}
static void Scheduler(void* arg) {
    (void)arg;
    for (;;) {
        OSThread* t = __osPopThread(&__osRunQueue);
        WebOsThreadControl* c;
        if (!t) {
            __osRunningThread = &sHostThread; sHostThread.state = OS_STATE_RUNNING;
            emscripten_fiber_swap(&sSchedulerFiber, &sHostFiber);
            continue;
        }
        c = FindControl(t);
        if (!c) { t->state = OS_STATE_STOPPED; continue; }
        t->state = OS_STATE_RUNNING; __osRunningThread = t;
        emscripten_fiber_swap(&sSchedulerFiber, &c->fiber);
        if (t->state == OS_STATE_STOPPED) ReleaseControl(t);
    }
}
static void ThreadEntry(void* arg) {
    WebOsThreadControl* c = (WebOsThreadControl*)arg;
    __osRunningThread = c->thread; c->thread->state = OS_STATE_RUNNING;
    c->entry(c->argument);
    c->thread->state = OS_STATE_STOPPED; YieldToScheduler(); abort();
}
void WebOsThreads_Init(void) {
    if (sInitialized) return;
    memset(sControls, 0, sizeof(sControls));
    memset(&sHostThread, 0, sizeof(sHostThread));
    memset(&sGameMainThread, 0, sizeof(sGameMainThread));
    __osThreadTail.next = NULL;
    __osRunQueue = (OSThread*)&__osThreadTail;
    __osActiveQueue = (OSThread*)&__osThreadTail;
    __osRunningThread = &sHostThread; __osFaultedThread = NULL;
    sHostThread.id = 0; sHostThread.priority = OS_PRIORITY_IDLE; sHostThread.state = OS_STATE_RUNNING;
    emscripten_fiber_init_from_current_context(&sHostFiber, sHostAsyncify, sizeof(sHostAsyncify));
    emscripten_fiber_init(&sSchedulerFiber, Scheduler, NULL,
        sSchedulerCStack, sizeof(sSchedulerCStack), sSchedulerAsyncify, sizeof(sSchedulerAsyncify));
    sInitialized = 1;
}
void WebOsThreads_RunReady(void) {
    if (!sInitialized) WebOsThreads_Init();
    if (!sSchedulerRunning && Peek(&__osRunQueue)) {
        sSchedulerRunning = 1;
        emscripten_fiber_swap(&sHostFiber, &sSchedulerFiber);
        sSchedulerRunning = 0; __osRunningThread = &sHostThread; sHostThread.state = OS_STATE_RUNNING;
    }
}
void WebOsThreads_RunMain(void (*entry)(void*), void* arg, OSId id, OSPri pri) {
    if (!entry) return;
    WebOsThreads_Init(); osCreateThread(&sGameMainThread, id, entry, arg, NULL, pri); osStartThread(&sGameMainThread);
}
void osCreateThread(OSThread* thread, OSId id, void (*entry)(void*), void* arg, void* stack, OSPri pri) {
    WebOsThreadControl* c;
    if (!thread || !entry) return;
    WebOsThreads_Init(); c = AllocateControl(thread); memset(thread, 0, sizeof(*thread));
    thread->id = id; thread->priority = pri; thread->state = OS_STATE_STOPPED;
    thread->context.a0 = (u64)(uintptr_t)arg; thread->context.sp = (u64)(uintptr_t)stack;
    thread->tlnext = __osActiveQueue; __osActiveQueue = thread;
    if (!c) return;
    c->entry = entry; c->argument = arg;
    emscripten_fiber_init(&c->fiber, ThreadEntry, c, c->cStack, WEB_OS_C_STACK_SIZE,
        c->asyncifyStack, WEB_OS_ASYNCIFY_STACK_SIZE);
}
void osStartThread(OSThread* thread) {
    if (!thread) return;
    WebOsThreads_Init();
    if (thread->state == OS_STATE_STOPPED || thread->state == OS_STATE_WAITING) {
        if (thread->queue) __osDequeueThread(thread->queue, thread);
        thread->state = OS_STATE_RUNNABLE; __osEnqueueThread(&__osRunQueue, thread);
    }
    WebOsThread_MaybePreempt();
}
void osStopThread(OSThread* thread) {
    OSThread* t = thread ? thread : __osRunningThread;
    if (!t) return;
    if (t == __osRunningThread && t != &sHostThread) {
        t->state = OS_STATE_STOPPED; YieldToScheduler(); abort();
    }
    if (t->queue) __osDequeueThread(t->queue, t);
    t->state = OS_STATE_STOPPED;
}
void osYieldThread(void) {
    OSThread* t = __osRunningThread;
    if (!t || t == &sHostThread) { WebOsThreads_RunReady(); return; }
    t->state = OS_STATE_RUNNABLE; __osEnqueueThread(&__osRunQueue, t); YieldToScheduler();
}
void osSetThreadPri(OSThread* thread, OSPri pri) {
    OSThread* t = thread ? thread : __osRunningThread;
    OSThread** oldQueue;
    OSThread* current;
    if (!t || t->priority == pri) return;
    oldQueue = t->queue;
    if (oldQueue) __osDequeueThread(oldQueue, t);
    t->priority = pri;
    if (t->state == OS_STATE_RUNNABLE) __osEnqueueThread(&__osRunQueue, t);
    else if (oldQueue && t->state == OS_STATE_WAITING) __osEnqueueThread(oldQueue, t);
    current = __osRunningThread;
    if (current == &sHostThread) WebOsThreads_RunReady();
    else if (current && Peek(&__osRunQueue) && Peek(&__osRunQueue)->priority > current->priority) {
        current->state = OS_STATE_RUNNABLE; __osEnqueueThread(&__osRunQueue, current); YieldToScheduler();
    }
}
OSPri osGetThreadPri(OSThread* thread) {
    OSThread* t = thread ? thread : __osRunningThread;
    return t ? t->priority : OS_PRIORITY_IDLE;
}
OSId osGetThreadId(OSThread* thread) {
    OSThread* t = thread ? thread : __osRunningThread;
    return t ? t->id : 0;
}
void osDestroyThread(OSThread* thread) {
    OSThread** p;
    OSThread* t = thread ? thread : __osRunningThread;
    if (!t) return;
    if (t == __osRunningThread && t != &sHostThread) { osStopThread(NULL); return; }
    if (t->queue) __osDequeueThread(t->queue, t);
    t->state = OS_STATE_STOPPED;
    p = &__osActiveQueue;
    while (*p && *p != (OSThread*)&__osThreadTail) {
        if (*p == t) { *p = t->tlnext; break; }
        p = &(*p)->tlnext;
    }
    t->tlnext = NULL; ReleaseControl(t);
}
void __osDispatchThread(void) { WebOsThreads_RunReady(); }
void __osEnqueueAndYield(OSThread** queue) {
    OSThread* t = __osRunningThread;
    if (t && t != &sHostThread) {
        t->state = queue ? OS_STATE_WAITING : OS_STATE_STOPPED;
        if (queue) __osEnqueueThread(queue, t);
        YieldToScheduler();
    } else WebOsThreads_RunReady();
}
void __osCleanupThread(void) { osStopThread(NULL); }
OSThread* __osGetActiveQueue(void) { return __osActiveQueue; }

s32 WebOsThread_BlockCurrent(OSThread** waitQueue) {
    OSThread* t = __osRunningThread;
    if (!sInitialized || !t || t == &sHostThread || !waitQueue) return -1;
    t->state = OS_STATE_WAITING; __osEnqueueThread(waitQueue, t); YieldToScheduler(); return 0;
}
void WebOsThread_WakeOne(OSThread** waitQueue) {
    OSThread* t = __osPopThread(waitQueue);
    if (t) { t->state = OS_STATE_RUNNABLE; __osEnqueueThread(&__osRunQueue, t); }
}
void WebOsThread_MaybePreempt(void) {
    OSThread* current = __osRunningThread;
    OSThread* next = Peek(&__osRunQueue);
    if (!next) return;
    if (current == &sHostThread) { WebOsThreads_RunReady(); return; }
    if (current && current->priority < next->priority) {
        current->state = OS_STATE_RUNNABLE; __osEnqueueThread(&__osRunQueue, current); YieldToScheduler();
    }
}
