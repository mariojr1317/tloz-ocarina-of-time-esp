#include "web/port/padmgr_web.h"

#include "libu64/pad.h"

static PadMgr sSmokePadMgr;
static Input sSmokeInputs[MAXCONTROLLERS];

void PadSmoke_Init(void) {
    PadMgr_Init(&sSmokePadMgr, 0, 0, 0, 0, 0);
}

void PadSmoke_Poll(void) {
    PadMgr_RequestPadData(&sSmokePadMgr, sSmokeInputs, true);
}

s32 PadSmoke_CurrentButtons(void) {
    return sSmokeInputs[0].cur.button;
}

s32 PadSmoke_PressedButtons(void) {
    return sSmokeInputs[0].press.button;
}

s32 PadSmoke_ReleasedButtons(void) {
    return sSmokeInputs[0].rel.button;
}

s32 PadSmoke_StickX(void) {
    return sSmokeInputs[0].cur.stick_x;
}

s32 PadSmoke_StickY(void) {
    return sSmokeInputs[0].cur.stick_y;
}

s32 PadSmoke_RelX(void) {
    return sSmokeInputs[0].rel.stick_x;
}

s32 PadSmoke_RelY(void) {
    return sSmokeInputs[0].rel.stick_y;
}
