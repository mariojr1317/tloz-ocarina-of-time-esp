#include "web/port/padmgr_web.h"

#include "libu64/pad.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define PAD_SMOKE_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define PAD_SMOKE_EXPORT
#endif

static PadMgr sSmokePadMgr;
static Input sSmokeInputs[MAXCONTROLLERS];

PAD_SMOKE_EXPORT void PadSmoke_Init(void) {
    PadMgr_Init(&sSmokePadMgr, 0, 0, 0, 0, 0);
}

PAD_SMOKE_EXPORT void PadSmoke_Poll(void) {
    PadMgr_RequestPadData(&sSmokePadMgr, sSmokeInputs, true);
}

PAD_SMOKE_EXPORT s32 PadSmoke_CurrentButtons(void) {
    return sSmokeInputs[0].cur.button;
}

PAD_SMOKE_EXPORT s32 PadSmoke_PressedButtons(void) {
    return sSmokeInputs[0].press.button;
}

PAD_SMOKE_EXPORT s32 PadSmoke_ReleasedButtons(void) {
    return sSmokeInputs[0].rel.button;
}

PAD_SMOKE_EXPORT s32 PadSmoke_StickX(void) {
    return sSmokeInputs[0].cur.stick_x;
}

PAD_SMOKE_EXPORT s32 PadSmoke_StickY(void) {
    return sSmokeInputs[0].cur.stick_y;
}

PAD_SMOKE_EXPORT s32 PadSmoke_RelX(void) {
    return sSmokeInputs[0].rel.stick_x;
}

PAD_SMOKE_EXPORT s32 PadSmoke_RelY(void) {
    return sSmokeInputs[0].rel.stick_y;
}
