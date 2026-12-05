#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "web/port/rom_web.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define WEB_ROM_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define WEB_ROM_EXPORT
#endif

#define WEB_ROM_MIN_HEADER_SIZE 0x40U

static uint8_t* sWebRomData;
static size_t sWebRomSize;

static int WebRom_IsMagic(const uint8_t* bytes, uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    return bytes[0] == a && bytes[1] == b && bytes[2] == c && bytes[3] == d;
}

WEB_ROM_EXPORT int WebRom_Load(const void* source, size_t size) {
    const uint8_t* input = (const uint8_t*)source;
    uint8_t* normalized;
    size_t i;
    int format;

    if (input == NULL || size < WEB_ROM_MIN_HEADER_SIZE || (size & 3U) != 0) {
        return -1;
    }

    if (WebRom_IsMagic(input, 0x80, 0x37, 0x12, 0x40)) {
        format = 0; /* .z64: canonical big-endian byte order */
    } else if (WebRom_IsMagic(input, 0x37, 0x80, 0x40, 0x12)) {
        format = 1; /* .v64: adjacent bytes swapped */
    } else if (WebRom_IsMagic(input, 0x40, 0x12, 0x37, 0x80)) {
        format = 2; /* .n64: bytes reversed within each 32-bit word */
    } else {
        return -1;
    }

    normalized = (uint8_t*)malloc(size);
    if (normalized == NULL) {
        return -2;
    }

    if (format == 0) {
        memcpy(normalized, input, size);
    } else if (format == 1) {
        for (i = 0; i < size; i += 2) {
            normalized[i] = input[i + 1];
            normalized[i + 1] = input[i];
        }
    } else {
        for (i = 0; i < size; i += 4) {
            normalized[i] = input[i + 3];
            normalized[i + 1] = input[i + 2];
            normalized[i + 2] = input[i + 1];
            normalized[i + 3] = input[i];
        }
    }

    free(sWebRomData);
    sWebRomData = normalized;
    sWebRomSize = size;
    return 0;
}

WEB_ROM_EXPORT void WebRom_Unload(void) {
    free(sWebRomData);
    sWebRomData = NULL;
    sWebRomSize = 0;
}

WEB_ROM_EXPORT size_t WebRom_GetSize(void) {
    return sWebRomSize;
}

WEB_ROM_EXPORT int WebRom_Read(uintptr_t romOffset, void* destination, size_t size) {
    if (sWebRomData == NULL || destination == NULL || romOffset > sWebRomSize) {
        return -1;
    }
    if (size > sWebRomSize - (size_t)romOffset) {
        return -1;
    }

    memcpy(destination, sWebRomData + (size_t)romOffset, size);
    return 0;
}

WEB_ROM_EXPORT int DmaMgr_DmaRomToRam(uintptr_t romOffset, void* destination, size_t size) {
    return WebRom_Read(romOffset, destination, size);
}
