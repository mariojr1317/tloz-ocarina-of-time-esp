#ifndef WEB_GAME_ENTRY_H
#define WEB_GAME_ENTRY_H

#include <stdint.h>
#include "ultra64.h"

/* Call WebRom_Load() before WebGame_Start(). */
void WebGame_Start(void);

/* Advance one browser video/retrace frame after a successful start. */
void WebGame_Frame(void);

/* Address of the framebuffer currently selected by the browser VI adapter. */
uintptr_t WebGame_GetFrameBuffer(void);

s32 WebGame_IsStarted(void);
s32 WebGame_LastStartupError(void);

#endif
