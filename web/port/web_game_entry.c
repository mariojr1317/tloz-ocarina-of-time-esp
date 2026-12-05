#include <stdint.h>
#include <string.h>

#include "ultra64.h"
#include "idle.h"
#include "main.h"
#include "stack.h"
#include "dma.h"
#include "web/port/os_thread_web.h"
#include "web/port/os_vi_web.h"
#include "web/port/web_game_entry.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define WEB_GAME_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define WEB_GAME_EXPORT
#endif

extern s32 WebDmaMgr_IsReady(void);

/* The browser uses the European GameCube Master Quest source configuration. */
OSViMode gViConfigMode;
u8 gViConfigModeType = OS_VI_NTSC_LAN1;

static OSThread sWebMainThread;
static STACK(sWebMainStack, 0x10000);
static s32 sWebGameStarted;
static s32 sWebGameStartupError;

WEB_GAME_EXPORT void WebGame_Start(void) {
    WebOS_Init();

    if (sWebGameStarted) {
        return;
    }

    if (WebDmaMgr_IsReady() == 0) {
        DmaMgr_Init();
    }

    if (WebDmaMgr_IsReady() == 0) {
        sWebGameStartupError = -1;
        return;
    }

    osCreateThread(&sWebMainThread, 1, Main, NULL, STACK_TOP(sWebMainStack), 10);
    if (sWebMainThread.state == OS_STATE_STOPPED) {
        sWebGameStartupError = -2;
        return;
    }

    sWebGameStarted = 1;
    osStartThread(&sWebMainThread);
    WebThread_Pump();
}

WEB_GAME_EXPORT s32 WebGame_IsStarted(void) {
    return sWebGameStarted;
}

WEB_GAME_EXPORT s32 WebGame_LastStartupError(void) {
    return sWebGameStartupError;
}
