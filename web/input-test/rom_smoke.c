#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "dma.h"
#include "web/port/rom_web.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define ROM_SMOKE_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define ROM_SMOKE_EXPORT
#endif

#define TEST_ROM_SIZE 0x4000U
#define TEST_DMA_TABLE_OFFSET 0x2000U
#define TEST_COMPRESSED_OFFSET 0x2100U

static uint8_t sTestRom[TEST_ROM_SIZE];
static uint8_t sDmaBuffer[32];
static uint8_t sVromBuffer[16];
static OSMesg sDmaNotifyMessages[1];
static OSMesgQueue sDmaNotifyQueue;
static DmaRequest sDmaRequest;

static void WriteBE32(uint8_t* destination, uint32_t value) {
    destination[0] = (uint8_t)(value >> 24);
    destination[1] = (uint8_t)(value >> 16);
    destination[2] = (uint8_t)(value >> 8);
    destination[3] = (uint8_t)value;
}

static void WriteDmaEntry(uint8_t* table, uint32_t index, uint32_t vromStart,
                          uint32_t vromEnd, uint32_t romStart, uint32_t romEnd) {
    uint8_t* entry = table + index * 16U;

    WriteBE32(entry, vromStart);
    WriteBE32(entry + 4, vromEnd);
    WriteBE32(entry + 8, romStart);
    WriteBE32(entry + 12, romEnd);
}

ROM_SMOKE_EXPORT void WebRom_TestCreateCanonical(void) {
    size_t i;
    uint8_t* table;

    memset(sTestRom, 0, sizeof(sTestRom));
    sTestRom[0] = 0x80;
    sTestRom[1] = 0x37;
    sTestRom[2] = 0x12;
    sTestRom[3] = 0x40;

    for (i = 4; i < sizeof(sTestRom); i++) {
        sTestRom[i] = (uint8_t)((i * 37U + 11U) & 0xFFU);
    }

    table = sTestRom + TEST_DMA_TABLE_OFFSET;
    WriteDmaEntry(table, 0, 0x00000000U, 0x00000100U, 0x00000000U, 0);
    WriteDmaEntry(table, 1, 0x00000100U, 0x00000200U, 0x00000100U, 0);
    WriteDmaEntry(table, 2, 0x00000200U, 0x00000300U, TEST_DMA_TABLE_OFFSET, 0);
    WriteDmaEntry(table, 3, 0x00000300U, 0x00000400U, 0x00000300U, 0);
    WriteDmaEntry(table, 4, 0x00000400U, 0x00000404U, TEST_COMPRESSED_OFFSET,
                  TEST_COMPRESSED_OFFSET + 0x18U);
    WriteDmaEntry(table, 5, 0, 0, 0, 0);

    /* Tiny Yaz0 stream: four literal bytes, padded to a 4-byte ROM boundary. */
    sTestRom[TEST_COMPRESSED_OFFSET + 0] = 'Y';
    sTestRom[TEST_COMPRESSED_OFFSET + 1] = 'a';
    sTestRom[TEST_COMPRESSED_OFFSET + 2] = 'z';
    sTestRom[TEST_COMPRESSED_OFFSET + 3] = '0';
    WriteBE32(sTestRom + TEST_COMPRESSED_OFFSET + 4, 4);
    memset(sTestRom + TEST_COMPRESSED_OFFSET + 8, 0, 8);
    sTestRom[TEST_COMPRESSED_OFFSET + 16] = 0xF0;
    sTestRom[TEST_COMPRESSED_OFFSET + 17] = 'W';
    sTestRom[TEST_COMPRESSED_OFFSET + 18] = 'A';
    sTestRom[TEST_COMPRESSED_OFFSET + 19] = 'S';
    sTestRom[TEST_COMPRESSED_OFFSET + 20] = 'M';
    sTestRom[TEST_COMPRESSED_OFFSET + 21] = 0;
    sTestRom[TEST_COMPRESSED_OFFSET + 22] = 0;
    sTestRom[TEST_COMPRESSED_OFFSET + 23] = 0;
}

ROM_SMOKE_EXPORT uintptr_t WebRom_TestSourcePtr(void) {
    return (uintptr_t)sTestRom;
}

ROM_SMOKE_EXPORT size_t WebRom_TestSourceSize(void) {
    return sizeof(sTestRom);
}

ROM_SMOKE_EXPORT int WebRom_TestReadDma(uint32_t offset, uint32_t size) {
    memset(sDmaBuffer, 0, sizeof(sDmaBuffer));
    if (DmaMgr_DmaRomToRam(offset, sDmaBuffer, size) != 0) {
        return -1;
    }
    return 0;
}

ROM_SMOKE_EXPORT int WebRom_TestDmaByte(int index) {
    return (index >= 0 && index < (int)sizeof(sDmaBuffer)) ? sDmaBuffer[index] : -1;
}

ROM_SMOKE_EXPORT uintptr_t WebRom_TestVromBufferPtr(void) {
    return (uintptr_t)sVromBuffer;
}

ROM_SMOKE_EXPORT int WebRom_TestInitDmaMgr(void) {
    DmaMgr_Init();
    return (gDmaDataTable[2].romStart == TEST_DMA_TABLE_OFFSET &&
            gDmaDataTable[3].file.vromStart == 0x300 &&
            gDmaDataTable[5].file.vromEnd == 0) ? 0 : -1;
}

ROM_SMOKE_EXPORT int WebRom_TestDmaMgrSync(void) {
    memset(sVromBuffer, 0, sizeof(sVromBuffer));
    return DmaMgr_RequestSync(sVromBuffer, 0x310, 16);
}

ROM_SMOKE_EXPORT int WebRom_TestDmaMgrAsync(void) {
    memset(sDmaNotifyMessages, 0, sizeof(sDmaNotifyMessages));
    memset(&sDmaNotifyQueue, 0, sizeof(sDmaNotifyQueue));
    sDmaNotifyQueue.msg = sDmaNotifyMessages;
    sDmaNotifyQueue.msgCount = 1;
    return DmaMgr_RequestAsync(&sDmaRequest, sVromBuffer, 0x310, 16, 0,
                               &sDmaNotifyQueue, (OSMesg)(uintptr_t)0x1234);
}

ROM_SMOKE_EXPORT int WebRom_TestDmaNotifyCount(void) {
    return sDmaNotifyQueue.validCount;
}

ROM_SMOKE_EXPORT int WebRom_TestDmaNotifyValue(void) {
    return (int)(uintptr_t)sDmaNotifyMessages[0];
}

ROM_SMOKE_EXPORT int WebRom_TestReadRawVrom(void) {
    memset(sVromBuffer, 0, sizeof(sVromBuffer));
    return WebRom_ReadVrom(0x310, sVromBuffer, 16);
}

ROM_SMOKE_EXPORT int WebRom_TestReadCompressedVrom(void) {
    memset(sVromBuffer, 0, sizeof(sVromBuffer));
    return WebRom_ReadVrom(0x400, sVromBuffer, 4);
}

ROM_SMOKE_EXPORT int WebRom_TestVromByte(int index) {
    return (index >= 0 && index < (int)sizeof(sVromBuffer)) ? sVromBuffer[index] : -1;
}
