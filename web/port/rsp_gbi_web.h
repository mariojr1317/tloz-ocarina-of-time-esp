#ifndef WEB_RSP_GBI_H
#define WEB_RSP_GBI_H

#include "ultra64.h"
#include "ultra64/gbi.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WEB_RSP_VERTEX_CACHE_SIZE 32
#define WEB_RSP_MAX_CALL_DEPTH 32

typedef struct WebRspVertex {
    f32 x;
    f32 y;
    f32 z;
    f32 r;
    f32 g;
    f32 b;
    f32 a;
} WebRspVertex;

/*
 * Decode the F3DEX2 commands implemented by this first backend slice.
 * This currently supports display-list calls, vertex loads, TRI1/TRI2 and
 * END. Other commands are counted as unsupported and do not emit geometry.
 * Positions are passed through as clip-space test coordinates; transforms,
 * lighting, texture state and RDP state are future milestones.
 *
 * Returns emitted vertex count, or a negative error code.
 */
s32 WebRsp_RunDisplayList(const Gfx* displayList, WebRspVertex* output, s32 outputCapacity,
                          s32* unsupportedCommands);

#ifdef __cplusplus
}
#endif

#endif
