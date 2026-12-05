#include <stddef.h>
#include <stdint.h>

#include <emscripten/fiber.h>
#include <emscripten/emscripten.h>

#define FIBER_STACK_SIZE 65536
#define FIBER_ASYNCIFY_STACK_SIZE 65536

static emscripten_fiber_t sMainFiber;
static emscripten_fiber_t sFiberA;
static emscripten_fiber_t sFiberB;

static _Alignas(16) uint8_t sMainAsyncifyStack[FIBER_ASYNCIFY_STACK_SIZE];
static _Alignas(16) uint8_t sFiberAStack[FIBER_STACK_SIZE];
static _Alignas(16) uint8_t sFiberAAsyncifyStack[FIBER_ASYNCIFY_STACK_SIZE];
static _Alignas(16) uint8_t sFiberBStack[FIBER_STACK_SIZE];
static _Alignas(16) uint8_t sFiberBAsyncifyStack[FIBER_ASYNCIFY_STACK_SIZE];

static char sFiberLog[16];
static int sFiberLogCount;

static void FiberLog(char value) {
    if (sFiberLogCount < (int)sizeof(sFiberLog)) {
        sFiberLog[sFiberLogCount++] = value;
    }
}

static void FiberA(void* arg) {
    (void)arg;

    FiberLog('A');
    emscripten_fiber_swap(&sFiberA, &sMainFiber);
    FiberLog('C');
    emscripten_fiber_swap(&sFiberA, &sMainFiber);

    for (;;) {
        emscripten_fiber_swap(&sFiberA, &sMainFiber);
    }
}

static void FiberB(void* arg) {
    (void)arg;

    FiberLog('B');
    emscripten_fiber_swap(&sFiberB, &sMainFiber);
    FiberLog('D');
    emscripten_fiber_swap(&sFiberB, &sMainFiber);

    for (;;) {
        emscripten_fiber_swap(&sFiberB, &sMainFiber);
    }
}

EMSCRIPTEN_KEEPALIVE int WebFiber_Run(void) {
    sFiberLogCount = 0;

    emscripten_fiber_init_from_current_context(
        &sMainFiber, sMainAsyncifyStack, sizeof(sMainAsyncifyStack));

    emscripten_fiber_init(
        &sFiberA, FiberA, NULL, sFiberAStack, sizeof(sFiberAStack),
        sFiberAAsyncifyStack, sizeof(sFiberAAsyncifyStack));

    emscripten_fiber_init(
        &sFiberB, FiberB, NULL, sFiberBStack, sizeof(sFiberBStack),
        sFiberBAsyncifyStack, sizeof(sFiberBAsyncifyStack));

    emscripten_fiber_swap(&sMainFiber, &sFiberA);
    emscripten_fiber_swap(&sMainFiber, &sFiberB);
    emscripten_fiber_swap(&sMainFiber, &sFiberA);
    emscripten_fiber_swap(&sMainFiber, &sFiberB);

    return sFiberLogCount;
}

EMSCRIPTEN_KEEPALIVE int WebFiber_LogByte(int index) {
    if (index < 0 || index >= sFiberLogCount) {
        return -1;
    }
    return (unsigned char)sFiberLog[index];
}
