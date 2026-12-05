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
    f32 u;
    f32 v;
    f32 r;
    f32 g;
    f32 b;
    f32 a;
} WebRspVertex;

typedef struct WebRspDiagnostics {
    u32 geometryMode;
    u32 primitiveColor;
    u32 environmentColor;
    u32 fogColor;
    u32 combineMux0;
    u32 combineMux1;
    u32 unsupportedCommands;
    u32 numLights;
    u8 hasPrimitiveColor;
    u8 hasEnvironmentColor;
    u8 hasFogColor;
    u8 hasCombine;
    u8 hasRdpFullSync;
} WebRspDiagnostics;

/*
 * Decode the F3DEX2 commands implemented by this first backend slice:
 * display-list calls, segment bases, modelview/projection matrices, vertex
 * loads, directional/ambient lighting, geometry flags, triangles and a subset
 * of RDP color state.
 *
 * It does not yet implement texture sampling, the full RDP combiner/raster
 * pipeline, clipping, sprite microcode or audio tasks.
 * Positions output to WebGL are clip-space coordinates.
 *
 * Returns emitted vertex count, or a negative error code.
 */
s32 WebRsp_RunDisplayList(const Gfx* displayList, WebRspVertex* output, s32 outputCapacity,
                          s32* unsupportedCommands);
void WebRsp_GetLastDiagnostics(WebRspDiagnostics* diagnostics);

#ifdef __cplusplus
}
#endif

#endif
