#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern void* malloc(size_t size);
extern void free(void* pointer);

#include "dma.h"
#include "romfile.h"
#include "web/port/rom_web.h"
#include "web/port/web_message_tables.h"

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
static size_t sWebDmaEntryCount;

/*
 * Small DMA-only smoke tests do not link the full runtime message adapter.
 * The game bootstrap links its strong implementation from
 * web_message_tables_web.c, which overrides this no-message fallback.
 */
__attribute__((weak)) s32 WebMessage_DmaRead(uintptr_t romAddress, void* destination, size_t size) {
    (void)romAddress;
    (void)destination;
    (void)size;
    return 0;
}

WEB_DMA_EXPORT s32 WebDmaMgr_IsReady(void) {
    return sWebDmaReady;
}

/* The original linker exposes these as *_SegmentRomStart/End symbols.
 * The browser resolves them from the matching DMADATA row at runtime. */
uintptr_t WebDmaMgr_GetVromStart(size_t index) {
    if (!sWebDmaReady || index >= sWebDmaEntryCount) {
        return 0;
    }
    return (uintptr_t)gDmaDataTable[index].file.vromStart;
}

uintptr_t WebDmaMgr_GetVromEnd(size_t index) {
    if (!sWebDmaReady || index >= sWebDmaEntryCount) {
        return 0;
    }
    return (uintptr_t)gDmaDataTable[index].file.vromEnd;
}

/*
 * Resolve compile-time RomFile handles emitted by ROM_FILE() in the browser
 * target. Normal RomFile values are passed through unchanged.
 */
int WebDmaMgr_ResolveRomFile(const RomFile* file, uintptr_t* outStart, uintptr_t* outEnd) {
    uintptr_t start;
    uintptr_t end;
    uintptr_t startTag;
    uintptr_t endTag;
    size_t index;

    if (file == NULL || outStart == NULL || outEnd == NULL) {
        return -1;
    }

    start = file->vromStart;
    end = file->vromEnd;
    startTag = start & (uintptr_t)0xFF000000U;
    endTag = end & (uintptr_t)0xFF000000U;

    if (startTag != (uintptr_t)0xF0000000U) {
        *outStart = start;
        *outEnd = end;
        return 0;
    }

    if (endTag != (uintptr_t)0xF1000000U &&
        endTag != (uintptr_t)0xF2000000U) {
        return -2;
    }

    index = (size_t)(start & (uintptr_t)0x00FFFFFFU);
    if (index != (size_t)(end & (uintptr_t)0x00FFFFFFU) ||
        !sWebDmaReady || index >= sWebDmaEntryCount) {
        return -3;
    }

    *outStart = (uintptr_t)gDmaDataTable[index].file.vromStart;
    *outEnd = (endTag == (uintptr_t)0xF2000000U)
                  ? *outStart
                  : (uintptr_t)gDmaDataTable[index].file.vromEnd;
    return (*outEnd >= *outStart) ? 0 : -4;
}

void DmaMgr_Init(void) {
    size_t count;
    size_t i;

    memset(gDmaDataTable, 0, sizeof(gDmaDataTable));
    sWebDmaReady = false;
    sWebDmaEntryCount = 0;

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
    sWebDmaEntryCount = count;
    sWebDmaReady = true;
}

/*
 * Read one complete original overlay image from the user's local ROM.
 * WebRom_ReadVrom handles both stored and Yaz0-compressed DMADATA entries.
 * The CSV-to-DMADATA index is generated from the matching baserom version.
 */
WEB_DMA_EXPORT void* WebDmaMgr_LoadOverlay(size_t index, size_t* outSize) {
    uintptr_t vromStart;
    uintptr_t vromEnd;
    size_t size;
    void* buffer;

    if (!sWebDmaReady || outSize == NULL || index >= sWebDmaEntryCount) {
        return NULL;
    }

    vromStart = gDmaDataTable[index].file.vromStart;
    vromEnd = gDmaDataTable[index].file.vromEnd;
    if (vromEnd <= vromStart) {
        return NULL;
    }

    size = (size_t)(vromEnd - vromStart);
    buffer = malloc(size);
    if (buffer == NULL) {
        return NULL;
    }

    if (DmaMgr_RequestSync(buffer, vromStart, size) != 0) {
        free(buffer);
        return NULL;
    }

    *outSize = size;
    return buffer;
}

WEB_DMA_EXPORT void WebDmaMgr_FreeOverlay(void* data) {
    if (data != NULL) {
        free(data);
    }
}

s32 DmaMgr_DmaRomToRam(uintptr_t rom, void* ram, size_t size) {
    return (s32)WebRom_Read(rom, ram, size);
}

s32 DmaMgr_RequestSync(void* ram, uintptr_t vrom, size_t size) {
    s32 messageRead;

    if (!sWebDmaReady) {
        return -1;
    }

    messageRead = WebMessage_DmaRead(vrom, ram, size);
    if (messageRead != 0) {
        return messageRead > 0 ? 0 : -1;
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
        /*
         * Use the browser libultra queue implementation so a fiber blocked
         * in osRecvMesg is made runnable when the DMA finishes.
         */
        return osSendMesg(queue, msg, OS_MESG_NOBLOCK);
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
