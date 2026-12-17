/*
 * The original src/libc64/fp.s defines qNaN0x10000 as the exact IEEE-754
 * word 0x7F810000. Emscripten cannot assemble the MIPS source, so expose the
 * same four data bytes through the float symbol declared by libc/math.h.
 */
#include <stdint.h>

union WebNanBits {
    uint32_t bits;
    float value;
};

union WebNanBits qNaN0x10000_storage = { .bits = 0x7F810000U };
extern float qNaN0x10000 __attribute__((alias("qNaN0x10000_storage")));
