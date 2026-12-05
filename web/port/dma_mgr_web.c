#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "dma.h"
#include "web/port/rom_web.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define WEB_DMA_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define WEB_DMA_EXPORT
#endif

/*
 * Single-threaded browser implementation of the project's DmaMgr interface.
 * Reads complete synchronously from the user's local ROM. This file replaces
 * src/boot/z_std_dma.c in a PLATFORM_WEB build; it is not linked alongside it.
 */
#define WEB_DMA_TABLE_CAPACITY 4097U

DmaEntry gDmaDataTable[WEB_DMA_TABLE_CAPACITY];
u32 gDmaMgrVerbose;
size_t gDmaMgrDmaBuffSize;

static s32 sWebDmaReady;

WEB_DMA_EXPORT s32 WebDmaMgr_IsReady(void) {
    return sWebDmaReady;
}

void DmaMgr_Init(void) {
    size_t count;
    size_t i;

    memset(gDmaDataTable, 0, sizeof(gDmaDataTable));
    sWebDmaReady = false;

    if (WebRom_FindDmaTable() != 0) {
        return;
    }

    count = WebRom_GetDmaEntryCount();
    if (count == 0 || count >= WEB_DMA_TABLE_CAPACITY) {
        return;
    }

    for (i = 0; i < count; i++) {
        WebRomDmaEntry entry;

        if (WebRom_GetDmaEntry(i, &entry) != 0) {
            memset(gDmaDataTable, 0, sizeof(gDmaDataTable));
            return;
        }

        gDmaDataTable[i].file.vromStart = entry.vromStart;
        gDmaDataTable[i].file.vromEnd = entry.vromEnd;
        gDmaDataTable[i].romStart = entry.romStart;
        gDmaDataTable[i].romEnd = entry.romEnd;
    }

    /* The original DmaMgr scans until an entry with vromEnd == 0. */
    gDmaDataTable[count].file.vromStart = 0;
    gDmaDataTable[count].file.vromEnd = 0;
    gDmaDataTable[count].romStart = 0;
    gDmaDataTable[count].romEnd = 0;
    sWebDmaReady = true;
}

s32 DmaMgr_DmaRomToRam(uintptr_t rom, void* ram, size_t size) {
    return (s32)WebRom_Read(rom, ram, size);
}

s32 DmaMgr_RequestSync(void* ram, uintptr_t vrom, size_t size) {
    if (!sWebDmaReady) {
        return -1;
    }

    return (s32)WebRom_ReadVrom(vrom, ram, size);
}

s32 DmaMgr_RequestAsync(DmaRequest* req, void* ram, uintptr_t vrom, size_t size, u32 unk,
                        OSMesgQueue* queue, OSMesg msg) {
    s32 result;

    (void)unk;
    if (req != NULL) {
        req->vromAddr = vrom;
        req->dramAddr = ram;
        req->size = size;
        req->filename = NULL;
        req->line = 0;
        req->unk_14 = 0;
        req->notifyQueue = queue;
        req->notifyMsg = msg;
    }

    /*
     * The browser backend is single-threaded: finish the transfer now, then
     * enqueue the completion message so existing callers can keep their API.
     */
    result = DmaMgr_RequestSync(ram, vrom, size);
    if (result != 0) {
        return result;
    }

    if (queue != NULL) {
        s32 slot;

        if (queue->msg == NULL || queue->msgCount <= 0 || queue->validCount >= queue->msgCount) {
            return -1;
        }

        slot = (queue->first + queue->validCount) % queue->msgCount;
        queue->msg[slot] = msg;
        queue->validCount++;
    }

    return 0;
}

s32 DmaMgr_AudioDmaHandler(OSPiHandle* piHandle, OSIoMesg* ioMessage, s32 direction) {
    if (ioMessage == NULL || direction != OS_READ) {
        return -1;
    }

    (void)piHandle;
    return DmaMgr_DmaRomToRam((uintptr_t)ioMessage->devAddr, ioMessage->dramAddr, ioMessage->size);
}

/*
 * Ocarina of Time cart builds do not use the 64DD drive transfer path.
 * Keep the symbol available for shared source files; normal cart DMA remains
 * available through DmaMgr_DmaRomToRam.
 */
void DmaMgr_DmaFromDriveRom(void* ram, uintptr_t rom, size_t size) {
    (void)ram;
    (void)rom;
    (void)size;
}
