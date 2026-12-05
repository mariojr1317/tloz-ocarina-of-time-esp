#include "web/port/padmgr_web.h"

#include "libu64/pad.h"
#include "skin_matrix.h"
#include "sys_math.h"
#include "sys_math3d.h"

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

/* Original angle routines from src/code/sys_math_atan.c. */
PAD_SMOKE_EXPORT s32 PadSmoke_Atan2Right(void) {
    return Math_Atan2S(1.0f, 0.0f);
}

PAD_SMOKE_EXPORT s32 PadSmoke_Atan2Up(void) {
    return Math_Atan2S(0.0f, 1.0f);
}

PAD_SMOKE_EXPORT s32 PadSmoke_Atan2Left(void) {
    return Math_Atan2S(-1.0f, 0.0f);
}

PAD_SMOKE_EXPORT s32 PadSmoke_Atan2Down(void) {
    return Math_Atan2S(0.0f, -1.0f);
}

/* Original geometry routine from src/code/sys_math3d.c. */
PAD_SMOKE_EXPORT f32 PadSmoke_VectorMagnitudeSquared(void) {
    Vec3f vector = { 3.0f, 4.0f, 12.0f };
    return Math3D_Vec3fMagnitudeSq(&vector);
}

/* Original skin-matrix routines from src/code/z_skin_matrix.c. */
PAD_SMOKE_EXPORT f32 PadSmoke_TranslatedVectorX(void) {
    MtxF matrix;
    Vec3f source = { 1.0f, 2.0f, 3.0f };
    Vec3f result;

    SkinMatrix_SetTranslate(&matrix, 5.0f, -2.0f, 7.0f);
    SkinMatrix_Vec3fMtxFMultXYZ(&matrix, &source, &result);
    return result.x;
}

PAD_SMOKE_EXPORT f32 PadSmoke_TranslatedVectorY(void) {
    MtxF matrix;
    Vec3f source = { 1.0f, 2.0f, 3.0f };
    Vec3f result;

    SkinMatrix_SetTranslate(&matrix, 5.0f, -2.0f, 7.0f);
    SkinMatrix_Vec3fMtxFMultXYZ(&matrix, &source, &result);
    return result.y;
}

PAD_SMOKE_EXPORT f32 PadSmoke_TranslatedVectorZ(void) {
    MtxF matrix;
    Vec3f source = { 1.0f, 2.0f, 3.0f };
    Vec3f result;

    SkinMatrix_SetTranslate(&matrix, 5.0f, -2.0f, 7.0f);
    SkinMatrix_Vec3fMtxFMultXYZ(&matrix, &source, &result);
    return result.z;
}

PAD_SMOKE_EXPORT f32 PadSmoke_ScaledVectorZ(void) {
    MtxF matrix;
    Vec3f source = { 1.0f, 2.0f, 3.0f };
    Vec3f result;

    SkinMatrix_SetScale(&matrix, 2.0f, 3.0f, 4.0f);
    SkinMatrix_Vec3fMtxFMultXYZ(&matrix, &source, &result);
    return result.z;
}
