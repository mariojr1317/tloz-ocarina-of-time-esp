#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "web/port/rom_web.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define ROM_SMOKE_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define ROM_SMOKE_EXPORT
#endif

#define TEST_ROM_SIZE 0x1000

static uint8_t sTestRom[TEST_ROM_SIZE];
static uint8_t sDmaBuffer[32];

ROM_SMOKE_EXPORT void WebRom_TestCreateCanonical(void) {
    size_t i;

    memset(sTestRom, 0, sizeof(sTestRom));
    sTestRom[0] = 0x80;
    sTestRom[1] = 0x37;
    sTestRom[2] = 0x12;
    sTestRom[3] = 0x40;

    for (i = 4; i < sizeof(sTestRom); i++) {
        sTestRom[i] = (uint8_t)((i * 37U + 11U) & 0xFFU);
    }
}

ROM_SMOKE_EXPORT uintptr_t WebRom_TestSourcePtr(void) {
    return (uintptr_t)sTestRom;
}

ROM_SMOKE_EXPORT size_t WebRom_TestSourceSize(void) {
    return sizeof(sTestRom);
}

ROM_SMOKE_EXPORT s32 WebRom_TestReadDma(uint32_t offset, uint32_t size) {
    memset(sDmaBuffer, 0, sizeof(sDmaBuffer));
    if (DmaMgr_DmaRomToRam(offset, sDmaBuffer, size) != 0) {
        return -1;
    }
    return 0;
}

ROM_SMOKE_EXPORT s32 WebRom_TestDmaByte(s32 index) {
    return (index >= 0 && index < (s32)sizeof(sDmaBuffer)) ? sDmaBuffer[index] : -1;
}
