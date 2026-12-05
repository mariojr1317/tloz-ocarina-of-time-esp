#include "z_actor_dlftbls.h"
#include "romfile.h"

/*
 * The decomp's actor C files are linked into the WebAssembly module instead
 * of being loaded as MIPS overlays. Keep each profile at its static address
 * and mark the code as persistent so Actor_FreeOverlay never frees code
 * memory owned by the WASM module.
 */
#define DEFINE_ACTOR(name, enumName, allocType, nameString) extern ActorProfile name##_Profile;
#define DEFINE_ACTOR_INTERNAL(name, enumName, allocType, nameString) extern ActorProfile name##_Profile;
#define DEFINE_ACTOR_UNSET(enumName)

#include "tables/actor_table.h"

#undef DEFINE_ACTOR
#undef DEFINE_ACTOR_INTERNAL
#undef DEFINE_ACTOR_UNSET

#define DEFINE_ACTOR(name, enumName, allocType, nameString)                                                  \
    {                                                                                                        \
        ROM_FILE_UNSET, (void*)&name##_Profile, (void*)&name##_Profile, (void*)&name##_Profile,             \
            &name##_Profile, NULL, ACTOROVL_ALLOC_PERSISTENT, 0,                                             \
    },
#define DEFINE_ACTOR_INTERNAL(name, enumName, allocType, nameString)                                         \
    { ROM_FILE_UNSET, NULL, NULL, NULL, &name##_Profile, NULL, allocType, 0 },
#define DEFINE_ACTOR_UNSET(enumName) { ROM_FILE_UNSET, NULL, NULL, NULL, NULL, NULL, 0, 0 },

ActorOverlay gActorOverlayTable[] = {
#include "tables/actor_table.h"
};

#undef DEFINE_ACTOR
#undef DEFINE_ACTOR_INTERNAL
#undef DEFINE_ACTOR_UNSET

s32 gMaxActorId;

void ActorOverlayTable_LogPrint(void) {
}

void ActorOverlayTable_Init(void) {
    gMaxActorId = ACTOR_ID_MAX;
}

void ActorOverlayTable_Cleanup(void) {
    gMaxActorId = 0;
}
