#ifndef WEB_PADMGR_H
#define WEB_PADMGR_H

/*
 * Browser input bridge for the original decompilation's PadMgr interface.
 *
 * This file is compiled instead of src/code/padmgr.c in a future PLATFORM_WEB
 * build. The game continues to consume the original Input and PadMgr types.
 */
#include "padmgr.h"

#ifdef __cplusplus
extern "C" {
#endif

void WebPadMgr_SetController(s32 port, s32 buttons, s32 stickX, s32 stickY);

#ifdef __cplusplus
}
#endif

#endif
