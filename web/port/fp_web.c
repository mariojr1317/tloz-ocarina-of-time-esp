/*
 * The original src/libc64/fp.s defines qNaN0x10000 as the 32-bit word
 * 0x7F810000. Emscripten cannot assemble the MIPS source, so preserve the
 * exact IEEE-754 payload as a data word for the original math code.
 */
#include "ultra64.h"

const u32 qNaN0x10000 = 0x7F810000U;
