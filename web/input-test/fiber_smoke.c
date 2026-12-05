#include <stdio.h>
#include <stdlib.h>
#include <emscripten/fiber.h>

#define FIBER_STACK_SIZE 16384
#define FIBER_ASYNCIFY_STACK_SIZE 16384

typedef struct WebTestFiber {
    emscripten_fiber_t context;
    unsigned char asyncifyStack[FIBER_ASYNCIFY_STACK_SIZE];
    _Alignas(16) unsigned char cStack[FIBER_STACK_SIZE];
} WebTestFiber;

static emscripten_fiber_t sMainFiber;
static unsigned char sMainAsyncifyStack[FIBER_ASYNCIFY_STACK_SIZE];
static WebTestFiber sFiberA;
static WebTestFiber sFiberB;
static char sOrder[8];
static int sOrderCount;

static void Record(char value) {
    if (sOrderCount < (int)sizeof(sOrder)) {
        sOrder[sOrderCount++] = value;
    }
}

static void FiberA(void* argument) {
    (void)argument;

    Record('A');
    emscripten_fiber_swap(&sFiberA.context, &sMainFiber);
    Record('C');
    emscripten_fiber_swap(&sFiberA.context, &sMainFiber);
    abort();
}

static void FiberB(void* argument) {
    (void)argument;

    Record('B');
    emscripten_fiber_swap(&sFiberB.context, &sMainFiber);
    Record('D');
    emscripten_fiber_swap(&sFiberB.context, &sMainFiber);
    abort();
}

int main(void) {
    emscripten_fiber_init_from_current_context(
        &sMainFiber, sMainAsyncifyStack, sizeof(sMainAsyncifyStack));

    emscripten_fiber_init(
        &sFiberA.context, FiberA, NULL,
        sFiberA.cStack, sizeof(sFiberA.cStack),
        sFiberA.asyncifyStack, sizeof(sFiberA.asyncifyStack));

    emscripten_fiber_init(
        &sFiberB.context, FiberB, NULL,
        sFiberB.cStack, sizeof(sFiberB.cStack),
        sFiberB.asyncifyStack, sizeof(sFiberB.asyncifyStack));

    emscripten_fiber_swap(&sMainFiber, &sFiberA.context);
    emscripten_fiber_swap(&sMainFiber, &sFiberB.context);
    emscripten_fiber_swap(&sMainFiber, &sFiberA.context);
    emscripten_fiber_swap(&sMainFiber, &sFiberB.context);

    sOrder[sOrderCount] = '\0';
    printf("FIBER_LOG:%s\n", sOrder);

    return (sOrderCount == 4 && sOrder[0] == 'A' && sOrder[1] == 'B' &&
            sOrder[2] == 'C' && sOrder[3] == 'D') ? 0 : 1;
}
