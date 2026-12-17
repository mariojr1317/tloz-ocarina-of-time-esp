#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern void* malloc(size_t size);
extern void free(void* pointer);

#include "message_data_static.h"
#include "romfile.h"
#include "web/port/rom_web.h"
#include "web/port/web_message_tables.h"
#include "web_message_config.h"

extern void* WebDmaMgr_LoadOverlay(size_t index, size_t* outSize);
extern void WebDmaMgr_FreeOverlay(void* data);

static u8* sNesMessageData;
static u8* sGerMessageData;
static u8* sFraMessageData;
static u8* sStaffMessageData;
static size_t sNesMessageSize;
static size_t sGerMessageSize;
static size_t sFraMessageSize;
static size_t sStaffMessageSize;
static s32 sMessageTablesReady;

static u16 WebMessage_ReadBE16(const u8* bytes) {
    return (u16)(((u16)bytes[0] << 8) | (u16)bytes[1]);
}

static u32 WebMessage_ReadBE32(const u8* bytes) {
    return ((u32)bytes[0] << 24) | ((u32)bytes[1] << 16) |
           ((u32)bytes[2] << 8) | (u32)bytes[3];
}

static s32 WebMessage_ResolveOffset(u32 address, size_t segmentSize, size_t* outOffset) {
    size_t offset = (size_t)(address & ~0x0F000000U);

    if (outOffset == NULL || offset > segmentSize) {
        return -1;
    }
    *outOffset = offset;
    return 0;
}

static void WebMessage_ReleaseSegments(void) {
    WebDmaMgr_FreeOverlay(sNesMessageData);
    WebDmaMgr_FreeOverlay(sGerMessageData);
    WebDmaMgr_FreeOverlay(sFraMessageData);
    WebDmaMgr_FreeOverlay(sStaffMessageData);
    sNesMessageData = NULL;
    sGerMessageData = NULL;
    sFraMessageData = NULL;
    sStaffMessageData = NULL;
    sNesMessageSize = 0U;
    sGerMessageSize = 0U;
    sFraMessageSize = 0U;
    sStaffMessageSize = 0U;
}

static void WebMessage_FreeTables(void) {
    free(sNesMessageEntryTablePtr);
    free(sGerMessageEntryTablePtr);
    free(sFraMessageEntryTablePtr);
    free(sStaffMessageEntryTablePtr);
    sNesMessageEntryTablePtr = NULL;
    sGerMessageEntryTablePtr = NULL;
    sFraMessageEntryTablePtr = NULL;
    sStaffMessageEntryTablePtr = NULL;
}

static s32 WebMessage_LoadSegment(size_t dmaIndex, u8** outData, size_t* outSize) {
    void* data;

    if (outData == NULL || outSize == NULL) {
        return -1;
    }
    data = WebDmaMgr_LoadOverlay(dmaIndex, outSize);
    if (data == NULL || *outSize == 0U) {
        if (data != NULL) {
            WebDmaMgr_FreeOverlay(data);
        }
        return -2;
    }
    *outData = (u8*)data;
    return 0;
}

static s32 WebMessage_LoadEntryTable(const u8* codeData, size_t codeSize,
                                     size_t tableOffset, const u8* messageData,
                                     size_t messageSize, MessageTableEntry** outTable,
                                     size_t* outCount) {
    size_t count = 0U;
    size_t i;
    MessageTableEntry* table;

    if (codeData == NULL || messageData == NULL || outTable == NULL ||
        tableOffset > codeSize ||
        codeSize - tableOffset < sizeof(u16)) {
        return -1;
    }

    /* The decomp's MessageTableEntry is an 8-byte big-endian ROM record:
     * textId, type/position byte, padding, and a segment-relative pointer. */
    while (count < 0x2000U) {
        size_t entryOffset = tableOffset + count * 8U;
        if (entryOffset > codeSize || codeSize - entryOffset < 8U) {
            return -2;
        }
        if (WebMessage_ReadBE16(codeData + entryOffset) == 0xFFFFU) {
            break;
        }
        count++;
    }
    if (count == 0U || count >= 0x2000U) {
        return -3;
    }

    table = (MessageTableEntry*)malloc((count + 1U) * sizeof(*table));
    if (table == NULL) {
        return -4;
    }

    for (i = 0; i < count; i++) {
        const u8* entry = codeData + tableOffset + i * 8U;
        size_t messageOffset;
        u32 address = WebMessage_ReadBE32(entry + 4U);

        if (WebMessage_ResolveOffset(address, messageSize, &messageOffset) != 0) {
            free(table);
            return -5;
        }

        table[i].textId = WebMessage_ReadBE16(entry);
        table[i].typePos = entry[2];
        table[i].segment = (const char*)(messageData + messageOffset);
    }

    table[count].textId = 0xFFFFU;
    table[count].typePos = 0U;
    table[count].segment = NULL;
    *outTable = table;
    if (outCount != NULL) {
        *outCount = count + 1U;
    }
    return 0;
}

static s32 WebMessage_LoadLanguagePointers(const u8* codeData, size_t codeSize,
                                           size_t tableOffset, size_t pointerCount,
                                           const u8* messageData, size_t messageSize,
                                           const char*** outTable) {
    size_t i;
    const char** table;

    if (codeData == NULL || messageData == NULL || outTable == NULL ||
        tableOffset > codeSize || pointerCount > (codeSize - tableOffset) / 4U) {
        return -1;
    }

    table = (const char**)malloc((pointerCount + 1U) * sizeof(*table));
    if (table == NULL) {
        return -2;
    }

    for (i = 0; i < pointerCount; i++) {
        size_t messageOffset;
        u32 address = WebMessage_ReadBE32(codeData + tableOffset + i * 4U);

        if (WebMessage_ResolveOffset(address, messageSize, &messageOffset) != 0) {
            free(table);
            return -3;
        }

        /* PAL message lookup only uses the numeric offset and length. The
         * browser-specific lookup converts these encoded values directly to
         * offsets and never dereferences them as C string pointers. */
        table[i] = (const char*)(uintptr_t)messageOffset;
    }
    table[pointerCount] = NULL;
    *outTable = table;
    return 0;
}

s32 WebMessageTables_Init(void) {
    u8* codeData = NULL;
    size_t codeSize = 0U;
    size_t nesEntryCount = 0U;
    size_t languagePointerCount;
    s32 result;

    if (sMessageTablesReady) {
        return 0;
    }

    WebMessage_FreeTables();
    WebMessage_ReleaseSegments();

    if (WebMessage_LoadSegment(WEB_MESSAGE_CODE_DMA_INDEX, &codeData, &codeSize) != 0) {
        return -1;
    }

    if (WebMessage_LoadSegment(WEB_MESSAGE_NES_DMA_INDEX, &sNesMessageData,
                               &sNesMessageSize) != 0 ||
        WebMessage_LoadSegment(WEB_MESSAGE_GER_DMA_INDEX, &sGerMessageData,
                               &sGerMessageSize) != 0 ||
        WebMessage_LoadSegment(WEB_MESSAGE_FRA_DMA_INDEX, &sFraMessageData,
                               &sFraMessageSize) != 0 ||
        WebMessage_LoadSegment(WEB_MESSAGE_STAFF_DMA_INDEX, &sStaffMessageData,
                               &sStaffMessageSize) != 0) {
        WebDmaMgr_FreeOverlay(codeData);
        WebMessage_ReleaseSegments();
        return -2;
    }

    result = WebMessage_LoadEntryTable(
        codeData, codeSize, WEB_MESSAGE_NES_TABLE_OFFSET,
        sNesMessageData, sNesMessageSize, &sNesMessageEntryTablePtr,
        &nesEntryCount);
    if (result != 0) {
        WebDmaMgr_FreeOverlay(codeData);
        return -3;
    }

    result = WebMessage_LoadEntryTable(
        codeData, codeSize, WEB_MESSAGE_STAFF_TABLE_OFFSET,
        sStaffMessageData, sStaffMessageSize, &sStaffMessageEntryTablePtr,
        NULL);
    if (result != 0) {
        WebMessage_FreeTables();
        WebDmaMgr_FreeOverlay(codeData);
        WebMessage_ReleaseSegments();
        return -4;
    }

    /* The German and French address tables omit the special 0xFFFC row,
     * but keep 0xFFFD. nesEntryCount includes the final 0xFFFF sentinel, so
     * subtract two to exclude both 0xFFFC and that sentinel. */
    if (nesEntryCount < 3U) {
        WebMessage_FreeTables();
        WebDmaMgr_FreeOverlay(codeData);
        WebMessage_ReleaseSegments();
        return -5;
    }
    languagePointerCount = nesEntryCount - 2U;
    result = WebMessage_LoadLanguagePointers(
        codeData, codeSize, WEB_MESSAGE_GER_TABLE_OFFSET, languagePointerCount,
        sGerMessageData, sGerMessageSize, &sGerMessageEntryTablePtr);
    if (result != 0) {
        WebMessage_FreeTables();
        WebDmaMgr_FreeOverlay(codeData);
        WebMessage_ReleaseSegments();
        return -6;
    }

    result = WebMessage_LoadLanguagePointers(
        codeData, codeSize, WEB_MESSAGE_FRA_TABLE_OFFSET, languagePointerCount,
        sFraMessageData, sFraMessageSize, &sFraMessageEntryTablePtr);
    WebDmaMgr_FreeOverlay(codeData);
    if (result != 0) {
        WebMessage_FreeTables();
        WebMessage_ReleaseSegments();
        return -7;
    }

    sMessageTablesReady = true;
    return 0;
}

s32 WebMessage_GetOrderedFontRange(s32* outOffset, s32* outSize) {
    MessageTableEntry* entry;
    const char* start = NULL;
    const char* end = NULL;
    if (!sMessageTablesReady || sNesMessageEntryTablePtr == NULL ||
        outOffset == NULL || outSize == NULL) {
        return -1;
    }

    for (entry = sNesMessageEntryTablePtr; entry->textId != 0xFFFFU; entry++) {
        if (entry->textId == 0xFFFCU) {
            start = entry->segment;
        } else if (entry->textId == 0xFFFDU) {
            end = entry->segment;
        }
    }

    if (start == NULL || end == NULL || end < start) {
        return -2;
    }

    *outOffset = (s32)(start - (const char*)sNesMessageData);
    *outSize = (s32)(end - start);
    return (*outOffset >= 0 && *outSize > 0) ? 0 : -3;
}

s32 WebMessage_DmaRead(uintptr_t romAddress, void* destination, size_t size) {
    struct MessageRegion {
        uintptr_t base;
        const u8* data;
        size_t size;
    };
    const struct MessageRegion regions[] = {
#if defined(WEB_PORT_HAS_SEGMENT_SYMBOLS)
        {WebDmaMgr_GetVromStart(WEB_ROMFILE_INDEX_nes_message_data_static), sNesMessageData, sNesMessageSize},
        {WebDmaMgr_GetVromStart(WEB_ROMFILE_INDEX_ger_message_data_static), sGerMessageData, sGerMessageSize},
        {WebDmaMgr_GetVromStart(WEB_ROMFILE_INDEX_fra_message_data_static), sFraMessageData, sFraMessageSize},
        {WebDmaMgr_GetVromStart(WEB_ROMFILE_INDEX_staff_message_data_static), sStaffMessageData, sStaffMessageSize},
#else
        {(uintptr_t)_nes_message_data_staticSegmentRomStart, sNesMessageData, sNesMessageSize},
        {(uintptr_t)_ger_message_data_staticSegmentRomStart, sGerMessageData, sGerMessageSize},
        {(uintptr_t)_fra_message_data_staticSegmentRomStart, sFraMessageData, sFraMessageSize},
        {(uintptr_t)_staff_message_data_staticSegmentRomStart, sStaffMessageData, sStaffMessageSize},
#endif
    };
    size_t i;

    if (destination == NULL) {
        return -1;
    }

    for (i = 0; i < sizeof(regions) / sizeof(regions[0]); i++) {
        uintptr_t offset;

        if (regions[i].data == NULL || romAddress < regions[i].base) {
            continue;
        }

        offset = romAddress - regions[i].base;
        if (offset > regions[i].size) {
            continue;
        }
        if (size > regions[i].size - (size_t)offset) {
            return -1;
        }
        memcpy(destination, regions[i].data + (size_t)offset, size);
        return 1;
    }

    return 0;
}
