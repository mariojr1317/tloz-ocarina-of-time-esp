#ifndef WEB_ROM_H
#define WEB_ROM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct WebRomDmaEntry {
    uint32_t vromStart;
    uint32_t vromEnd;
    uint32_t romStart;
    uint32_t romEnd;
} WebRomDmaEntry;

/*
 * Load a user-selected N64 ROM into browser-owned WASM memory.
 * Input formats .z64, .v64 and .n64 are normalized to canonical .z64 byte order.
 */
int WebRom_Load(const void* source, size_t size);
void WebRom_Unload(void);
size_t WebRom_GetSize(void);

/* Raw physical-ROM reads. */
int WebRom_Read(uintptr_t romOffset, void* destination, size_t size);
int DmaMgr_DmaRomToRam(uintptr_t romOffset, void* destination, size_t size);

/* Locate and expose the 16-byte dmadata records in the loaded ROM. */
int WebRom_FindDmaTable(void);
size_t WebRom_GetDmaEntryCount(void);
int WebRom_GetDmaEntry(size_t index, WebRomDmaEntry* entry);

/* Read a VROM range; compressed files must be requested as a whole file. */
int WebRom_ReadVrom(uintptr_t vromAddress, void* destination, size_t size);

#ifdef __cplusplus
}
#endif

#endif
