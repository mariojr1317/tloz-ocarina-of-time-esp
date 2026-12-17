#ifndef ROMFILE_H
#define ROMFILE_H

#include <stddef.h>
#include "stdint.h"

typedef struct RomFile {
    /* 0x00 */ uintptr_t vromStart;
    /* 0x04 */ uintptr_t vromEnd;
} RomFile; // size = 0x8


#if defined(WEB_PORT_HAS_SEGMENT_SYMBOLS)
#include "web/port/web_segment_symbols.h"

uintptr_t WebDmaMgr_GetVromStart(size_t index);
uintptr_t WebDmaMgr_GetVromEnd(size_t index);
int WebDmaMgr_ResolveRomFile(const RomFile* file, uintptr_t* outStart, uintptr_t* outEnd);

/* Resolve linker-style ROM segment names through the selected ROM's DMADATA. */
#define WEB_ROM_SEGMENT_START(name) WebDmaMgr_GetVromStart(WEB_ROMFILE_INDEX(name))
#define WEB_ROM_SEGMENT_END(name) WebDmaMgr_GetVromEnd(WEB_ROMFILE_INDEX(name))

/*
 * Global RomFile tables need compile-time constants. Store a compact
 * DMADATA-row handle here and resolve it only when Play_LoadFile reads it.
 * The upper byte distinguishes a start, end, and empty-end handle from VROM.
 */
#define WEB_ROMFILE_INDEX(name) WEB_ROMFILE_INDEX_EXPAND(name)
#define WEB_ROMFILE_INDEX_EXPAND(name) WEB_ROMFILE_INDEX_##name
#define WEB_ROMFILE_START_HANDLE(index) \
    ((uintptr_t)(((index) == 0xFFFFU) ? 0U : (0xF0000000U | (index))))
#define WEB_ROMFILE_END_HANDLE(index) \
    ((uintptr_t)(((index) == 0xFFFFU) ? 0U : (0xF1000000U | (index))))
#define WEB_ROMFILE_EMPTY_END_HANDLE(index) \
    ((uintptr_t)(((index) == 0xFFFFU) ? 0U : (0xF2000000U | (index))))

#define ROM_FILE(name) \
    { WEB_ROMFILE_START_HANDLE(WEB_ROMFILE_INDEX(name)), WEB_ROMFILE_END_HANDLE(WEB_ROMFILE_INDEX(name)) }
#define ROM_FILE_EMPTY(name) \
    { WEB_ROMFILE_START_HANDLE(WEB_ROMFILE_INDEX(name)), WEB_ROMFILE_EMPTY_END_HANDLE(WEB_ROMFILE_INDEX(name)) }
#else
#define WEB_ROM_SEGMENT_START(name) ((uintptr_t)_##name##SegmentRomStart)
#define WEB_ROM_SEGMENT_END(name) ((uintptr_t)_##name##SegmentRomEnd)
#define ROM_FILE(name) \
    { (uintptr_t)_##name##SegmentRomStart, (uintptr_t)_##name##SegmentRomEnd }
#define ROM_FILE_EMPTY(name) \
    { (uintptr_t)_##name##SegmentRomStart, (uintptr_t)_##name##SegmentRomStart }
#endif

#define ROM_FILE_UNSET \
    { 0, 0 }

#endif
