#include <stddef.h>
#include <string.h>

#include "ultra64.h"
#include "ultra64/gbi.h"
#include "web/port/rsp_gbi_web.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define RSP_SMOKE_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define RSP_SMOKE_EXPORT
#endif

static Vtx sTestVertices[3] = {
    { .v = { { -800, -700, 0 }, 0, { 0, 0 }, { 255, 40, 30, 255 } } },
    { .v = { { 800, -700, 0 }, 0, { 0, 0 }, { 30, 255, 40, 255 } } },
    { .v = { { 0, 800, 0 }, 0, { 0, 0 }, { 30, 40, 255, 255 } } },
};

static Gfx sTriangleList[] = {
    gsSPVertex(sTestVertices, 3, 0),
    gsSP1Triangle(0, 1, 2, 0),
    gsSPEndDisplayList(),
};

static Gfx sRootList[] = {
    gsSPDisplayList(sTriangleList),
    gsSPEndDisplayList(),
};

static Gfx sSegmentList[] = {
    gsSPSegment(14, sTestVertices),
    gsSPVertex((Vtx*)0x0E000000, 3, 0),
    gsSP1Triangle(0, 1, 2, 0),
    gsSPEndDisplayList(),
};

static Mtx sScaleMatrix;
static Mtx sScaleMatrixHalf;
static Gfx sMatrixList[4];
static Gfx sMatrixStackList[7];
static Gfx sStateList[5];
static WebRspDiagnostics sDiagnostics;
static WebRspVertex sOutput[12];
static s32 sOutputCount;
static s32 sUnsupportedCount;
static u16 sRasterFramebuffer[320 * 240];
static Gfx sRasterList[5];

static void WebRsp_BuildMatrixList(void) {
    f32 matrix[4][4] = {
        { 1.0f / 1024.0f, 0.0f, 0.0f, 0.0f },
        { 0.0f, 1.0f / 1024.0f, 0.0f, 0.0f },
        { 0.0f, 0.0f, 1.0f / 32768.0f, 0.0f },
        { 0.0f, 0.0f, 0.0f, 1.0f },
    };
    f32 halfScale[4][4] = {
        { 1.0f / 2048.0f, 0.0f, 0.0f, 0.0f },
        { 0.0f, 1.0f / 2048.0f, 0.0f, 0.0f },
        { 0.0f, 0.0f, 1.0f / 32768.0f, 0.0f },
        { 0.0f, 0.0f, 0.0f, 1.0f },
    };
    Gfx* command = sMatrixList;

    /* Use the original libultra fixed-point matrix conversion. */
    guMtxF2L(matrix, &sScaleMatrix);
    guMtxF2L(halfScale, &sScaleMatrixHalf);
    gSPMatrix(command++, &sScaleMatrix, G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);
    gSPVertex(command++, sTestVertices, 3, 0);
    gSP1Triangle(command++, 0, 1, 2, 0);
    gSPEndDisplayList(command++);
}

static void WebRsp_BuildMatrixStackList(void) {
    Gfx* command = sMatrixStackList;

    gSPMatrix(command++, &sScaleMatrix, G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);
    gSPMatrix(command++, &sScaleMatrixHalf, G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_PUSH);
    gSPVertex(command++, sTestVertices, 3, 0);
    gSP1Triangle(command++, 0, 1, 2, 0);
    gSPPopMatrix(command++, G_MTX_MODELVIEW);
    gSP1Triangle(command++, 0, 1, 2, 0);
    gSPEndDisplayList(command++);
}

RSP_SMOKE_EXPORT s32 WebRsp_TestRun(void) {
    sOutputCount = WebRsp_RunDisplayList(sRootList, sOutput, 12, &sUnsupportedCount);
    return sOutputCount;
}

RSP_SMOKE_EXPORT s32 WebRsp_TestSegmentRun(void) {
    sOutputCount = WebRsp_RunDisplayList(sSegmentList, sOutput, 12, &sUnsupportedCount);
    return sOutputCount;
}

RSP_SMOKE_EXPORT s32 WebRsp_TestMatrixRun(void) {
    WebRsp_BuildMatrixList();
    sOutputCount = WebRsp_RunDisplayList(sMatrixList, sOutput, 12, &sUnsupportedCount);
    return sOutputCount;
}

RSP_SMOKE_EXPORT s32 WebRsp_TestMatrixStackRun(void) {
    WebRsp_BuildMatrixList();
    WebRsp_BuildMatrixStackList();
    sOutputCount = WebRsp_RunDisplayList(sMatrixStackList, sOutput, 12, &sUnsupportedCount);
    return sOutputCount;
}

RSP_SMOKE_EXPORT s32 WebRsp_TestStateRun(void) {
    Gfx* command = sStateList;

    gSPSetGeometryMode(command++, G_LIGHTING | G_SHADE | G_SHADING_SMOOTH);
    gSPClearGeometryMode(command++, G_LIGHTING);
    gDPSetPrimColor(command++, 0, 0, 200, 100, 50, 255);
    gDPSetEnvColor(command++, 10, 20, 30, 255);
    gSPEndDisplayList(command++);

    sOutputCount = WebRsp_RunDisplayList(sStateList, sOutput, 12, &sUnsupportedCount);
    WebRsp_GetLastDiagnostics(&sDiagnostics);
    return sOutputCount;
}

RSP_SMOKE_EXPORT s32 WebRsp_TestRasterRun(void) {
    Gfx* command = sRasterList;

    memset(sRasterFramebuffer, 0, sizeof(sRasterFramebuffer));
    gDPSetColorImage(command++, G_IM_FMT_RGBA, G_IM_SIZ_16b, 320, sRasterFramebuffer);
    gDPSetScissor(command++, 0, 0, 0, 320, 240);
    gSPVertex(command++, sTestVertices, 3, 0);
    gSP1Triangle(command++, 0, 1, 2, 0);
    gSPEndDisplayList(command++);

    sOutputCount = WebRsp_RunDisplayList(sRasterList, sOutput, 12, &sUnsupportedCount);
    return sOutputCount;
}

RSP_SMOKE_EXPORT u32 WebRsp_TestRasterCenter(void) {
    return sRasterFramebuffer[120 * 320 + 160];
}

RSP_SMOKE_EXPORT u32 WebRsp_TestRasterOutside(void) {
    return sRasterFramebuffer[0];
}

RSP_SMOKE_EXPORT u32 WebRsp_TestGeometryMode(void) {
    return sDiagnostics.geometryMode;
}

RSP_SMOKE_EXPORT u32 WebRsp_TestExpectedGeometryMode(void) {
    return G_SHADE | G_SHADING_SMOOTH;
}

RSP_SMOKE_EXPORT u32 WebRsp_TestPrimitiveColor(void) {
    return sDiagnostics.primitiveColor;
}

RSP_SMOKE_EXPORT u32 WebRsp_TestEnvironmentColor(void) {
    return sDiagnostics.environmentColor;
}

RSP_SMOKE_EXPORT s32 WebRsp_TestStateFlags(void) {
    return sDiagnostics.hasPrimitiveColor && sDiagnostics.hasEnvironmentColor;
}

RSP_SMOKE_EXPORT s32 WebRsp_TestUnsupportedCount(void) {
    return sUnsupportedCount;
}

RSP_SMOKE_EXPORT uintptr_t WebRsp_TestOutputPtr(void) {
    return (uintptr_t)sOutput;
}

RSP_SMOKE_EXPORT f32 WebRsp_TestVertexX(s32 index) {
    return (index >= 0 && index < sOutputCount) ? sOutput[index].x : 9999.0f;
}

RSP_SMOKE_EXPORT f32 WebRsp_TestVertexY(s32 index) {
    return (index >= 0 && index < sOutputCount) ? sOutput[index].y : 9999.0f;
}

RSP_SMOKE_EXPORT f32 WebRsp_TestVertexR(s32 index) {
    return (index >= 0 && index < sOutputCount) ? sOutput[index].r : -1.0f;
}

RSP_SMOKE_EXPORT f32 WebRsp_TestVertexG(s32 index) {
    return (index >= 0 && index < sOutputCount) ? sOutput[index].g : -1.0f;
}

RSP_SMOKE_EXPORT f32 WebRsp_TestVertexB(s32 index) {
    return (index >= 0 && index < sOutputCount) ? sOutput[index].b : -1.0f;
}
