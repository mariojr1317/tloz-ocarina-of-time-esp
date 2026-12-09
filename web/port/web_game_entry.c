#include <stdint.h>
#include <string.h>

#include "ultra64.h"
#include "idle.h"
#include "main.h"
#include "stack.h"
#include "vi_mode.h"
#include "dma.h"
#include "web/port/os_thread_web.h"
#include "web/port/os_vi_web.h"
#include "web/port/web_game_entry.h"
#include "web/port/web_message_tables.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define WEB_GAME_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define WEB_GAME_EXPORT
#endif

extern s32 WebDmaMgr_IsReady(void);
extern s32 WebAssets_LoadAllOverlayStatics(void);
extern OSViMode osViModeNtscLan1;

/*
 * This target follows the same GC EU Master Quest video configuration as the
 * original project's OOT_VERSION=14 build. The browser supplies retraces and
 * framebuffer presentation; the game still owns its normal Main/Graph loop.
 */
OSViMode gViConfigMode;
u8 gViConfigModeType = OS_VI_NTSC_LAN1;

static OSThread sWebMainThread;
static STACK(sWebMainStack, 0x10000);
static s32 sWebGameStarted;
static s32 sWebGameStartupError;

static void WebGame_ConfigureVideo(void) {
    osCreateViManager(OS_PRIORITY_VIMGR);

    /* Match Idle_ThreadEntry for non-debug GameCube builds (60 Hz). */
    gViConfigModeType = OS_VI_NTSC_LAN1;
    gViConfigMode = osViModeNtscLan1;
    gViConfigFeatures = OS_VI_GAMMA_OFF | OS_VI_DITHER_FILTER_ON;
    gViConfigXScale = 1.0f;
    gViConfigYScale = 1.0f;
    D_80009430 = 1;

    osViSetMode(&gViConfigMode);
    ViConfig_UpdateVi(true);
    osViBlack(true);
}

/*
 * Call after WebRom_Load() with a ROM matching this source configuration.
 * Code is already linked into WASM, so unlike the console boot thread this
 * entry intentionally does not DMA the original MIPS code segment.
 */
WEB_GAME_EXPORT void WebGame_Start(void) {
    WebOS_Init();

    if (sWebGameStarted) {
        return;
    }

    sWebGameStartupError = 0;
    if (WebDmaMgr_IsReady() == 0) {
        DmaMgr_Init();
    }

    if (WebDmaMgr_IsReady() == 0) {
        sWebGameStartupError = -1;
        return;
    }

    /* The original message indexes and text bytes live in ROM segments. */
    if (WebMessageTables_Init() != 0) {
        sWebGameStartupError = -5;
        return;
    }

    /*
     * Overlay-local textures, vertices and display lists are not synthetic
     * defaults: restore them from the matching original ROM before any game
     * state or actor can draw.
     */
    if (WebAssets_LoadAllOverlayStatics() != 0) {
        sWebGameStartupError = -4;
        return;
    }

    WebGame_ConfigureVideo();

    osCreateThread(&sWebMainThread, 1, Main, NULL, STACK_TOP(sWebMainStack), 10);
    if (sWebMainThread.id != 1) {
        sWebGameStartupError = -2;
        return;
    }

    osStartThread(&sWebMainThread);
    WebThread_Pump();

    if (sWebMainThread.state == OS_STATE_STOPPED) {
        sWebGameStartupError = -3;
        return;
    }

    sWebGameStarted = 1;
}

WEB_GAME_EXPORT void WebGame_Frame(void) {
    if (sWebGameStarted) {
        WebOS_OnFrame();
    }
}

WEB_GAME_EXPORT uintptr_t WebGame_GetFrameBuffer(void) {
    void* frameBuffer = osViGetCurrentFramebuffer();

    if (frameBuffer == NULL) {
        frameBuffer = osViGetNextFramebuffer();
    }
    return (uintptr_t)frameBuffer;
}

WEB_GAME_EXPORT s32 WebGame_IsStarted(void) {
    return sWebGameStarted;
}

WEB_GAME_EXPORT s32 WebGame_LastStartupError(void) {
    return sWebGameStartupError;
}
