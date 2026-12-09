#include "ultra64.h"

/*
 * WebAssembly linear memory is coherent and instruction/data cache
 * maintenance is managed by the browser engine. These libultra entry points
 * therefore intentionally do no work on the web target.
 */
void osWritebackDCache(void* vaddr, s32 nbytes) {
    (void)vaddr;
    (void)nbytes;
}

void osInvalDCache(void* vaddr, s32 nbytes) {
    (void)vaddr;
    (void)nbytes;
}

void osInvalICache(void* vaddr, s32 nbytes) {
    (void)vaddr;
    (void)nbytes;
}

void osWritebackDCacheAll(void) {
}

/* Debug output has no physical console on the web target. */
s32 osSyncPrintf(const char* format, ...) {
    (void)format;
    return 0;
}
