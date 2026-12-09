#include <stdarg.h>
#include <stdio.h>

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

/* Preserve original diagnostics without requiring a console device. */
s32 osSyncPrintf(const char* format, ...) {
    va_list args;
    s32 result;

    va_start(args, format);
    result = vfprintf(stderr, format, args);
    va_end(args);
    return result;
}
