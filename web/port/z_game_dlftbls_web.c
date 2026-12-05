#include "console_logo_state.h"
#include "file_select_state.h"
#include "map_select_state.h"
#include "play_state.h"
#include "setup_state.h"
#include "title_setup_state.h"
#include "z_game_dlftbls.h"

/*
 * Web builds link the original GameState C sources into the WASM module.
 * Their functions therefore already have final wasm32 addresses; no MIPS
 * overlay binaries or runtime relocation are involved.
 */
#define WEB_GAMESTATE_ENTRY(typeName)                                                                        \
    {                                                                                                        \
        NULL, ROM_FILE_UNSET, NULL, NULL, NULL, typeName##_Init, typeName##_Destroy, NULL, NULL, 0,          \
            sizeof(typeName##State),                                                                         \
    }

#define DEFINE_GAMESTATE_INTERNAL(typeName, enumName) WEB_GAMESTATE_ENTRY(typeName),
#define DEFINE_GAMESTATE(typeName, enumName, name) WEB_GAMESTATE_ENTRY(typeName),

GameStateOverlay gGameStateOverlayTable[] = {
#include "tables/gamestate_table.h"
};

#undef DEFINE_GAMESTATE
#undef DEFINE_GAMESTATE_INTERNAL
#undef WEB_GAMESTATE_ENTRY
