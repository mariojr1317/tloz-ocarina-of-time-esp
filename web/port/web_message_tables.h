#ifndef WEB_MESSAGE_TABLES_H
#define WEB_MESSAGE_TABLES_H

#include <stddef.h>
#include <stdint.h>

#include "message_data_static.h"

/*
 * The original game expresses text DMA as SegmentRomStart + byte offset.
 * On WebAssembly use marker addresses outside the ROM/VROM range so ordinary
 * DMA reads can never be mistaken for message-buffer reads.
 */
#if PLATFORM_WEB
#define _nes_message_data_staticSegmentRomStart ((u8*)(uintptr_t)0xF1000000U)
#define _ger_message_data_staticSegmentRomStart ((u8*)(uintptr_t)0xF2000000U)
#define _fra_message_data_staticSegmentRomStart ((u8*)(uintptr_t)0xF3000000U)
#define _staff_message_data_staticSegmentRomStart ((u8*)(uintptr_t)0xF4000000U)
#endif

#ifdef __cplusplus
extern "C" {
#endif

extern MessageTableEntry* sNesMessageEntryTablePtr;
extern const char** sGerMessageEntryTablePtr;
extern const char** sFraMessageEntryTablePtr;
extern MessageTableEntry* sStaffMessageEntryTablePtr;

s32 WebMessageTables_Init(void);
s32 WebMessage_GetOrderedFontRange(s32* outOffset, s32* outSize);

/* Returns 1 when the address belongs to a browser message segment, 0 when
 * it is an ordinary ROM address, and -1 for a bad message-segment read. */
s32 WebMessage_DmaRead(uintptr_t romAddress, void* destination, size_t size);

#ifdef __cplusplus
}
#endif

#endif
