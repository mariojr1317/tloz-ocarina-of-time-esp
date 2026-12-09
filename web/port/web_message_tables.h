#ifndef WEB_MESSAGE_TABLES_H
#define WEB_MESSAGE_TABLES_H

#include <stddef.h>
#include <stdint.h>

#include "message_data_static.h"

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
