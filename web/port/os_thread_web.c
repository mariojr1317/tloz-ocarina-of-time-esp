#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ultra64.h"
#include "web/port/os_thread_web.h"

#include <emscripten/fiber.h>

#define WEB_THREAD_MAX_COUNT 32
#define WEB_THREAD_STACK_SIZE 0x10000
#define WEB_THREAD_ASYNCIFY_STACK_SIZE 0x10000
#define WEB_THREAD_PUMP_BUDGET 256

typedef struct WebThreadContext {
    OSThread* thread;
    void (*entry)(void*);
    void* argument;
    emscripten_fiber_t fiber;
    _Alignas(16) u8 cStack[WEB_THREAD_STACK_SIZE];
    u8 asyncifyStack[WEB_THREAD_ASYNCIFY_STACK_SIZE];
    u8 allocated;
    u8 fiberInitialized;
    u8 finished;
} WebThreadContext;

__OSThreadTail __osThreadTail = { NULL, OS_PRIORITY_THREADTAIL };
OSThread* __osRunQueue = (OSThread*)&__osThreadTail;
OSThread* __osActiveQueue = (OSThread*)&__osThreadTail;
OSThread* __osRunningThread = NULL;
OSThread* __osFaultedThread = NULL;

static WebThreadContext sWebThreads[WEB_THREAD_MAX_COUNT];
static emscripten_fiber_t sSchedulerFiber;
static _Alignas(16) u8 sSchedulerAsyncifyStack[WEB_THREAD_ASYNCIFY_STACK_SIZE];
static s32 sWebThreadInitialized;
static s32 sPumpActive;

static WebThreadContext* WebThread_Find(OSThread* thread) {
    s32 i;

    if (thread == NULL) {
        return NULL;
    }

    for (i = 0; i < WEB_THREAD_MAX_COUNT; i++) {
        if (sWebThreads[i].allocated && sWebThreads[i].thread == thread) {
            return &sWebThreads[i];
        }
    }

    return NULL;
}

static WebThreadContext* WebThread_Allocate(OSThread* thread) {
    s32 i;

    for (i = 0; i < WEB_THREAD_MAX_COUNT; i++) {
        if (!sWebThreads[i].allocated) {
            WebThreadContext* context = &sWebThreads[i];

            memset(context, 0, sizeof(*context));
            context->allocated = true;
            context->thread = thread;
            return context;
        }
    }

    return NULL;
}

void __osEnqueueThread(OSThread** queue, OSThread* thread) {
    OSThread* predecessor = (OSThread*)queue;
    OSThread* successor = predecessor->next;

    while (successor != NULL && successor->priority >= thread->priority) {
        predecessor = successor;
        successor = predecessor->next;
    }

    thread->next = successor;
    predecessor->next = thread;
    thread->queue = queue;
}

OSThread* __osPopThread(OSThread** queue) {
    OSThread* thread = *queue;

    if (thread == NULL || thread == (OSThread*)&__osThreadTail) {
        return NULL;
    }

    *queue = thread->next;
    thread->next = NULL;
    thread->queue = NULL;
    return thread;
}

void __osDequeueThread(OSThread** queue, OSThread* thread) {
    OSThread* predecessor = (OSThread*)queue;
    OSThread* successor = predecessor->next;

    while (successor != NULL && successor != thread) {
        predecessor = successor;
        successor = predecessor->next;
    }

    if (successor == thread) {
        predecessor->next = thread->next;
        thread->next = NULL;
        thread->queue = NULL;
    }
}

static void WebThread_InitializeFiber(WebThreadContext* context);

static void WebThread_Entry(void* argument) {
    WebThreadContext* context = (WebThreadContext*)argument;

    for (;;) {
        context->entry(context->argument);
        context->finished = true;
        context->thread->state = OS_STATE_STOPPED;
        WebThread_YieldCurrent();
    }
}

void WebThread_Init(void) {
    if (sWebThreadInitialized) {
        return;
    }

    memset(sWebThreads, 0, sizeof(sWebThreads));
    __osThreadTail.next = NULL;
    __osThreadTail.priority = OS_PRIORITY_THREADTAIL;
    __osRunQueue = (OSThread*)&__osThreadTail;
    __osActiveQueue = (OSThread*)&__osThreadTail;
    __osRunningThread = NULL;
    __osFaultedThread = NULL;
    sPumpActive = false;
    sWebThreadInitialized = true;
}

static void WebThread_InitializeFiber(WebThreadContext* context) {
    context->finished = false;
    emscripten_fiber_init(&context->fiber, WebThread_Entry, context, context->cStack,
                          sizeof(context->cStack), context->asyncifyStack,
                          sizeof(context->asyncifyStack));
    context->fiberInitialized = true;
}

void WebThread_YieldCurrent(void) {
    WebThreadContext* context = WebThread_Find(__osRunningThread);

    if (context == NULL || !sPumpActive) {
        return;
    }

    __osRunningThread = NULL;
    emscripten_fiber_swap(&context->fiber, &sSchedulerFiber);
}

static void WebThread_PreemptIfNeeded(void) {
    if (__osRunningThread != NULL && __osRunQueue->priority > __osRunningThread->priority) {
        OSThread* running = __osRunningThread;

        running->state = OS_STATE_RUNNABLE;
        __osEnqueueThread(&__osRunQueue, running);
        WebThread_YieldCurrent();
    }
}

void WebThread_Pump(void) {
    s32 budget = WEB_THREAD_PUMP_BUDGET;

    WebThread_Init();

    if (sPumpActive) {
        return;
    }

    sPumpActive = true;
    emscripten_fiber_init_from_current_context(&sSchedulerFiber, sSchedulerAsyncifyStack,
                                                sizeof(sSchedulerAsyncifyStack));

    while (__osRunQueue->next != NULL && budget-- > 0) {
        OSThread* thread = __osPopThread(&__osRunQueue);
        WebThreadContext* context;

        if (thread == NULL) {
            break;
        }

        if (thread->state != OS_STATE_RUNNABLE) {
            continue;
        }

        context = WebThread_Find(thread);
        if (context == NULL || !context->fiberInitialized) {
            thread->state = OS_STATE_STOPPED;
            continue;
        }

        thread->state = OS_STATE_RUNNING;
        __osRunningThread = thread;
        emscripten_fiber_swap(&sSchedulerFiber, &context->fiber);
        __osRunningThread = NULL;
    }

    sPumpActive = false;
}

void osCreateThread(OSThread* thread, OSId id, void (*entry)(void*), void* argument, void* stack,
                    OSPri priority) {
    WebThreadContext* context;

    (void)stack;
    WebThread_Init();

    context = WebThread_Find(thread);
    if (context == NULL) {
        context = WebThread_Allocate(thread);
    }
    if (context == NULL) {
        thread->state = OS_STATE_STOPPED;
        return;
    }

    context->entry = entry;
    context->argument = argument;

    thread->id = id;
    thread->priority = priority;
    thread->next = NULL;
    thread->queue = NULL;
    thread->context.pc = (u32)(uintptr_t)entry;
    thread->context.a0 = (u64)(uintptr_t)argument;
    thread->context.sp = (u64)(uintptr_t)(context->cStack + sizeof(context->cStack));
    thread->context.ra = 0;
    thread->fp = 0;
    thread->state = OS_STATE_STOPPED;
    thread->flags = 0;

    WebThread_InitializeFiber(context);

    thread->tlnext = __osActiveQueue;
    __osActiveQueue = thread;
}

void osStartThread(OSThread* thread) {
    WebThread_Init();

    if (thread == NULL) {
        return;
    }

    if (thread->state == OS_STATE_WAITING && thread->queue != NULL) {
        __osDequeueThread(thread->queue, thread);
    }

    if (thread->state == OS_STATE_STOPPED) {
        WebThreadContext* context = WebThread_Find(thread);

        if (context != NULL && context->finished) {
            WebThread_InitializeFiber(context);
        }
    }

    if (thread->state == OS_STATE_STOPPED || thread->state == OS_STATE_WAITING) {
        thread->state = OS_STATE_RUNNABLE;
        thread->queue = NULL;
        thread->next = NULL;
        __osEnqueueThread(&__osRunQueue, thread);
    }

    WebThread_PreemptIfNeeded();
}

void osYieldThread(void) {
    OSThread* thread = __osRunningThread;

    if (thread == NULL) {
        return;
    }

    thread->state = OS_STATE_RUNNABLE;
    __osEnqueueThread(&__osRunQueue, thread);
    WebThread_YieldCurrent();
}

void osStopThread(OSThread* thread) {
    OSThread* target = (thread == NULL) ? __osRunningThread : thread;

    if (target == NULL) {
        return;
    }

    if (target == __osRunningThread) {
        target->state = OS_STATE_STOPPED;
        WebThread_YieldCurrent();
        return;
    }

    if (target->queue != NULL) {
        __osDequeueThread(target->queue, target);
    }
    target->state = OS_STATE_STOPPED;
}

void osDestroyThread(OSThread* thread) {
    OSThread** active;
    WebThreadContext* context;

    if (thread == NULL) {
        return;
    }

    if (thread == __osRunningThread) {
        osStopThread(NULL);
    } else if (thread->queue != NULL) {
        __osDequeueThread(thread->queue, thread);
    }

    active = &__osActiveQueue;
    while (*active != NULL && *active != (OSThread*)&__osThreadTail) {
        if (*active == thread) {
            *active = thread->tlnext;
            break;
        }
        active = &(*active)->tlnext;
    }

    context = WebThread_Find(thread);
    if (context != NULL) {
        memset(context, 0, sizeof(*context));
    }

    thread->state = OS_STATE_STOPPED;
}

OSId osGetThreadId(OSThread* thread) {
    if (thread == NULL) {
        thread = __osRunningThread;
    }
    return (thread != NULL) ? thread->id : 0;
}

OSPri osGetThreadPri(OSThread* thread) {
    if (thread == NULL) {
        thread = __osRunningThread;
    }
    return (thread != NULL) ? thread->priority : OS_PRIORITY_IDLE;
}

void osSetThreadPri(OSThread* thread, OSPri priority) {
    if (thread == NULL) {
        thread = __osRunningThread;
    }
    if (thread == NULL || thread->priority == priority) {
        return;
    }

    if (thread->queue != NULL) {
        OSThread** queue = thread->queue;

        __osDequeueThread(queue, thread);
        thread->priority = priority;
        __osEnqueueThread(queue, thread);
    } else {
        thread->priority = priority;
    }

    WebThread_PreemptIfNeeded();
}

void __osEnqueueAndYield(OSThread** queue) {
    if (__osRunningThread == NULL) {
        return;
    }
    if (queue != NULL) {
        __osEnqueueThread(queue, __osRunningThread);
    }
    WebThread_YieldCurrent();
}

void __osDispatchThread(void) {
    WebThread_Pump();
}

void __osCleanupThread(void) {
    osStopThread(NULL);
}
