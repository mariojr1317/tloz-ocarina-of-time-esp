#include "z_actor_dlftbls.h"
#include "romfile.h"

/*
 * The WebAssembly build links original actor C sources as static code.
 * A NULL vramStart makes the original Actor_Spawn path use the profile
 * directly, bypassing MIPS overlay allocation and relocation.
 */
#define DEFINE_ACTOR(name, enumName, allocType, nameString) extern ActorProfile name##_Profile;
#define DEFINE_ACTOR_INTERNAL(name, enumName, allocType, nameString) extern ActorProfile name##_Profile;
#define DEFINE_ACTOR_UNSET(enumName)

#include "tables/actor_table.h"

#undef DEFINE_ACTOR
#undef DEFINE_ACTOR_INTERNAL
#undef DEFINE_ACTOR_UNSET

#define DEFINE_ACTOR(name, enumName, allocType, nameString)                                                  \
    { ROM_FILE_UNSET, NULL, NULL, NULL, &name##_Profile, NULL, allocType, 0 },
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
