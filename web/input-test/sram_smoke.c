#include <stdio.h>
#include <string.h>

#include "sram.h"
#include "ss_sram.h"
#include "ultra64.h"

static u8 sWritten[64];
static u8 sReadBack[64];

int main(void) {
    uintptr_t address = (uintptr_t)OS_K1_TO_PHYSICAL(0xA8000000) + 0x1234;
    size_t i;

    for (i = 0; i < sizeof(sWritten); i++) {
        sWritten[i] = (u8)((i * 37 + 11) & 0xFF);
    }

    SsSram_ReadWrite((s32)address, sWritten, sizeof(sWritten), OS_WRITE);
    memset(sReadBack, 0, sizeof(sReadBack));
    SsSram_ReadWrite((s32)address, sReadBack, sizeof(sReadBack), OS_READ);

    if (memcmp(sWritten, sReadBack, sizeof(sWritten)) != 0) {
        puts("FAIL: browser SRAM read-back mismatch");
        return 1;
    }

    puts("PASS: original SsSram API reads and writes through the browser adapter");
    return 0;
}
