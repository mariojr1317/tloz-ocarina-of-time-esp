#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "web/port/rom_web.h"
#include "yaz0.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define WEB_ROM_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define WEB_ROM_EXPORT
#endif

#define WEB_ROM_MIN_HEADER_SIZE 0x40U
#define WEB_ROM_SCAN_LIMIT 0x400000U
#define WEB_ROM_MAX_DMA_ENTRIES 4096U
#define WEB_ROM_DMA_ENTRY_SIZE 16U
#define WEB_ROM_DMA_TABLE_ENTRY_INDEX 2U
#define WEB_ROM_ABSENT 0xFFFFFFFFU

static uint8_t* sWebRomData;
static size_t sWebRomSize;
static size_t sDmaTableOffset;
static size_t sDmaEntryCount;

static uint32_t WebRom_ReadBE32(const uint8_t* bytes) {
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) | (uint32_t)bytes[3];
}

static void WebRom_WriteBE32(uint8_t* bytes, uint32_t value) {
    bytes[0] = (uint8_t)(value >> 24);
    bytes[1] = (uint8_t)(value >> 16);
    bytes[2] = (uint8_t)(value >> 8);
    bytes[3] = (uint8_t)value;
}

static int WebRom_IsMagic(const uint8_t* bytes, uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    return bytes[0] == a && bytes[1] == b && bytes[2] == c && bytes[3] == d;
}

static int WebRom_ReadDmaEntryAt(size_t offset, WebRomDmaEntry* entry) {
    const uint8_t* bytes;

    if (sWebRomData == NULL || entry == NULL ||
        offset > sWebRomSize || sWebRomSize - offset < WEB_ROM_DMA_ENTRY_SIZE) {
        return -1;
    }

    bytes = sWebRomData + offset;
    entry->vromStart = WebRom_ReadBE32(bytes);
    entry->vromEnd = WebRom_ReadBE32(bytes + 4);
    entry->romStart = WebRom_ReadBE32(bytes + 8);
    entry->romEnd = WebRom_ReadBE32(bytes + 12);
    return 0;
}

/*
 * The dmadata file is itself described by record 2, whose physical ROM start
 * points to the table bytes. Find that self-reference, then validate the
 * ordered 16-byte VROM/ROM records and their terminator before accepting it.
 */
static int WebRom_ValidateDmaTable(size_t candidate, size_t* entryCount) {
    WebRomDmaEntry current;
    WebRomDmaEntry previous;
    size_t index;
    int havePrevious = 0;

    if (WebRom_ReadDmaEntryAt(candidate + WEB_ROM_DMA_TABLE_ENTRY_INDEX * WEB_ROM_DMA_ENTRY_SIZE,
                              &current) != 0) {
        return 0;
    }

    if (current.romStart != candidate || current.vromEnd <= current.vromStart ||
        current.romEnd != 0) {
        return 0;
    }

    if ((uint64_t)current.romStart + (current.vromEnd - current.vromStart) > sWebRomSize) {
        return 0;
    }

    for (index = 0; index < WEB_ROM_MAX_DMA_ENTRIES; index++) {
        uint64_t storedSize;

        if (WebRom_ReadDmaEntryAt(candidate + index * WEB_ROM_DMA_ENTRY_SIZE, &current) != 0) {
            return 0;
        }

        if (current.vromStart == 0 && current.vromEnd == 0) {
            if (index < 4) {
                return 0;
            }
            *entryCount = index;
            return 1;
        }

        if (current.vromEnd <= current.vromStart) {
            return 0;
        }

        if (havePrevious && current.vromStart < previous.vromEnd) {
            return 0;
        }

        if (current.romStart == WEB_ROM_ABSENT && current.romEnd == WEB_ROM_ABSENT) {
            /* File not present in this revision. */
        } else if (current.romEnd == 0) {
            storedSize = (uint64_t)current.vromEnd - current.vromStart;
            if ((uint64_t)current.romStart + storedSize > sWebRomSize) {
                return 0;
            }
        } else {
            if (current.romStart == WEB_ROM_ABSENT || current.romEnd < current.romStart ||
                current.romEnd > sWebRomSize) {
                return 0;
            }
        }

        previous = current;
        havePrevious = 1;
    }

    return 0;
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
        format = 0;
    } else if (WebRom_IsMagic(input, 0x37, 0x80, 0x40, 0x12)) {
        format = 1;
    } else if (WebRom_IsMagic(input, 0x40, 0x12, 0x37, 0x80)) {
        format = 2;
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
    sDmaTableOffset = 0;
    sDmaEntryCount = 0;
    return 0;
}

WEB_ROM_EXPORT void WebRom_Unload(void) {
    free(sWebRomData);
    sWebRomData = NULL;
    sWebRomSize = 0;
    sDmaTableOffset = 0;
    sDmaEntryCount = 0;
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

WEB_ROM_EXPORT int WebRom_FindDmaTable(void) {
    size_t candidate;
    size_t scanEnd;

    if (sWebRomData == NULL || sWebRomSize < 0x1000) {
        return -1;
    }

    scanEnd = sWebRomSize - 3 * WEB_ROM_DMA_ENTRY_SIZE;
    if (scanEnd > WEB_ROM_SCAN_LIMIT) {
        scanEnd = WEB_ROM_SCAN_LIMIT;
    }

    for (candidate = 0x1000; candidate < scanEnd; candidate += 4) {
        size_t count = 0;

        if (WebRom_ValidateDmaTable(candidate, &count)) {
            sDmaTableOffset = candidate;
            sDmaEntryCount = count;
            return 0;
        }
    }

    sDmaTableOffset = 0;
    sDmaEntryCount = 0;
    return -1;
}

WEB_ROM_EXPORT size_t WebRom_GetDmaEntryCount(void) {
    return sDmaEntryCount;
}

WEB_ROM_EXPORT int WebRom_GetDmaEntry(size_t index, WebRomDmaEntry* entry) {
    if (sDmaEntryCount == 0 || index >= sDmaEntryCount || entry == NULL) {
        return -1;
    }

    return WebRom_ReadDmaEntryAt(sDmaTableOffset + index * WEB_ROM_DMA_ENTRY_SIZE, entry);
}

WEB_ROM_EXPORT int WebRom_ReadVrom(uintptr_t vromAddress, void* destination, size_t size) {
    size_t i;
    WebRomDmaEntry entry;

    if (destination == NULL || size == 0 || sDmaEntryCount == 0) {
        return -1;
    }

    for (i = 0; i < sDmaEntryCount; i++) {
        uintptr_t relativeOffset;
        size_t uncompressedSize;

        if (WebRom_GetDmaEntry(i, &entry) != 0) {
            return -1;
        }
        if (vromAddress < entry.vromStart || vromAddress >= entry.vromEnd) {
            continue;
        }
        if (entry.romStart == WEB_ROM_ABSENT && entry.romEnd == WEB_ROM_ABSENT) {
            return -2;
        }

        uncompressedSize = (size_t)(entry.vromEnd - entry.vromStart);
        if (entry.romEnd == 0) {
            relativeOffset = vromAddress - entry.vromStart;
            if (relativeOffset > uncompressedSize || size > uncompressedSize - relativeOffset) {
                return -3;
            }
            return WebRom_Read((uintptr_t)entry.romStart + relativeOffset, destination, size);
        }

        /* Yaz0 assets are stored as whole files and cannot be DMAed by slice. */
        if (vromAddress != entry.vromStart || size != uncompressedSize) {
            return -3;
        }
        {
            uint8_t header[8];
            uint32_t decodedSize;

            if (WebRom_Read(entry.romStart, header, sizeof(header)) != 0 ||
                !WebRom_IsMagic(header, 'Y', 'a', 'z', '0')) {
                return -4;
            }
            decodedSize = WebRom_ReadBE32(header + 4);
            if (decodedSize != uncompressedSize || entry.romEnd <= entry.romStart) {
                return -4;
            }
        }

        Yaz0_Decompress(entry.romStart, (u8*)destination, entry.romEnd - entry.romStart);
        return 0;
    }

    return -5;
}
