#include "ultra64.h"

/* libultra declares this IDO libm constant as a data symbol. */
f32 __libm_qnan_f = __builtin_nanf("");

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
void osSyncPrintf(const char* format, ...) {
    (void)format;
}
