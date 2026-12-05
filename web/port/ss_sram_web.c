#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sram.h"
#include "ss_sram.h"
#include "ultra64.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define WEB_SRAM_EXPORT EMSCRIPTEN_KEEPALIVE

/*
 * Keep the original SaveContext/Sram API. The browser stores exactly the
 * original 0x8000-byte SRAM image; no save-file format is reimplemented here.
 */
EM_JS(s32, WebSram_LoadFromStorage, (u8* destination, size_t size), {
    const key = "oot-decomp-gc-eu-mq-sram-v1";
    try {
        const encoded = localStorage.getItem(key);
        if (encoded === null) {
            HEAPU8.fill(0, destination, destination + size);
            return 0;
        }

        const bytes = atob(encoded);
        if (bytes.length !== size) {
            HEAPU8.fill(0, destination, destination + size);
            return -1;
        }

        for (let i = 0; i < size; i++) {
            HEAPU8[destination + i] = bytes.charCodeAt(i);
        }
        return 1;
    } catch (error) {
        HEAPU8.fill(0, destination, destination + size);
        return -2;
    }
});

EM_JS(s32, WebSram_SaveToStorage, (const u8* source, size_t size), {
    const key = "oot-decomp-gc-eu-mq-sram-v1";
    try {
        let binary = "";
        const chunkSize = 0x2000;
        for (let offset = 0; offset < size; offset += chunkSize) {
            const end = Math.min(offset + chunkSize, size);
            binary += String.fromCharCode.apply(
                null,
                HEAPU8.subarray(source + offset, source + end)
            );
        }
        localStorage.setItem(key, btoa(binary));
        return 0;
    } catch (error) {
        return -1;
    }
});
#else
#define WEB_SRAM_EXPORT
static s32 WebSram_LoadFromStorage(u8* destination, size_t size) {
    memset(destination, 0, size);
    return 0;
}
static s32 WebSram_SaveToStorage(const u8* source, size_t size) {
    (void)source;
    (void)size;
    return 0;
}
#endif

#define WEB_SRAM_PHYSICAL_BASE ((uintptr_t)OS_K1_TO_PHYSICAL(0xA8000000))

static u8 sWebSram[SRAM_SIZE];
static uintptr_t sWebSramOffset;
static s32 sWebSramLoaded;
static s32 sWebSramLastError;

static void WebSram_EnsureLoaded(void) {
    if (!sWebSramLoaded) {
        s32 loadStatus = WebSram_LoadFromStorage(sWebSram, sizeof(sWebSram));
        sWebSramLastError = (loadStatus < 0) ? loadStatus : 0;
        sWebSramLoaded = true;
    }
}

void SsSram_Init(s32 addr, u8 handleType, u8 handleDomain, u8 handleLatency, u8 handlePageSize,
                 u8 handleRelDuration, u8 handlePulse, u32 handleSpeed) {
    uintptr_t physicalAddress = (uintptr_t)(u32)addr;

    (void)handleType;
    (void)handleDomain;
    (void)handleLatency;
    (void)handlePageSize;
    (void)handleRelDuration;
    (void)handlePulse;
    (void)handleSpeed;

    WebSram_EnsureLoaded();
    sWebSramOffset = (physicalAddress >= WEB_SRAM_PHYSICAL_BASE)
                         ? physicalAddress - WEB_SRAM_PHYSICAL_BASE
                         : SRAM_SIZE;
}

void SsSram_Dma(void* dramAddr, size_t size, s32 direction) {
    if (dramAddr == NULL || sWebSramOffset > SRAM_SIZE || size > SRAM_SIZE - sWebSramOffset) {
        sWebSramLastError = -3;
        return;
    }

    WebSram_EnsureLoaded();
    if (direction == OS_READ) {
        memcpy(dramAddr, sWebSram + sWebSramOffset, size);
        return;
    }

    if (direction == OS_WRITE) {
        memcpy(sWebSram + sWebSramOffset, dramAddr, size);
        sWebSramLastError = WebSram_SaveToStorage(sWebSram, sizeof(sWebSram));
        return;
    }

    sWebSramLastError = -4;
}

void SsSram_ReadWrite(s32 addr, void* dramAddr, size_t size, s32 direction) {
    SsSram_Init(addr, DEVICE_TYPE_SRAM, PI_DOMAIN2, 5, 0xD, 2, 0xC, 0);
    SsSram_Dma(dramAddr, size, direction);
}

WEB_SRAM_EXPORT s32 WebSram_GetLastError(void) {
    return sWebSramLastError;
}

WEB_SRAM_EXPORT uintptr_t WebSram_GetSize(void) {
    return sizeof(sWebSram);
}
