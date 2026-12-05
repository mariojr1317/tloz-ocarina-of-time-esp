#include "effect.h"
#include "romfile.h"

/* Soft-sprite effect profiles are linked into the WebAssembly module. */
#define DEFINE_EFFECT_SS(name, enumName) extern EffectSsProfile name##_Profile;
#define DEFINE_EFFECT_SS_UNSET(enumName)

#include "tables/effect_ss_table.h"

#undef DEFINE_EFFECT_SS
#undef DEFINE_EFFECT_SS_UNSET

#define DEFINE_EFFECT_SS(name, enumName) { ROM_FILE_UNSET, NULL, NULL, NULL, &name##_Profile, 0 },
#define DEFINE_EFFECT_SS_UNSET(enumName) { ROM_FILE_UNSET, NULL, NULL, NULL, NULL, 0 },

EffectSsOverlay gEffectSsOverlayTable[EFFECT_SS_TYPE_MAX] = {
#include "tables/effect_ss_table.h"
};

#undef DEFINE_EFFECT_SS
#undef DEFINE_EFFECT_SS_UNSET
