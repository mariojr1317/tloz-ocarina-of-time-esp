#ifndef WEB_ROM_H
#define WEB_ROM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Load a user-selected N64 ROM into browser-owned WASM memory.
 * The input is copied and normalized to canonical big-endian .z64 byte order.
 *
 * Returns 0 on success, -1 for an invalid header/length and -2 on allocation
 * failure. The previous ROM remains loaded when a new file is rejected.
 */
int WebRom_Load(const void* source, size_t size);
void WebRom_Unload(void);
size_t WebRom_GetSize(void);

/* Read canonical ROM bytes using N64 physical-ROM offsets. */
int WebRom_Read(uintptr_t romOffset, void* destination, size_t size);

/* Low-level entry point used by the original DmaMgr API. */
int DmaMgr_DmaRomToRam(uintptr_t romOffset, void* destination, size_t size);

#ifdef __cplusplus
}
#endif

#endif
