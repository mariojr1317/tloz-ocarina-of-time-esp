#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="${ROOT}/build/web-game-bootstrap-probe"
mkdir -p "$OUT"
make -C "${ROOT}/tools/assets/n64texconv"
python3 "${ROOT}/web/prepare_overlay_sources.py" --version gc-eu-mq --output "$OUT"
python3 "${ROOT}/web/generate_asset_headers.py" --version gc-eu-mq --prefix scenes objects overlays textures misc code --web-segmented-addresses --output "${OUT}/headers"
# Some shared scene declarations are only present in the non-MQ GC-EU config.
python3 "${ROOT}/web/generate_asset_headers.py" --version gc-eu --prefix scenes --web-segmented-addresses --output "${OUT}/headers"
python3 "${ROOT}/web/generate_web_asset_overrides.py" --generated-root "${OUT}/headers" --output-root "${OUT}/headers"
python3 "${ROOT}/web/generate_web_segment_symbols.py" --csv "${ROOT}/baseroms/gc-eu-mq/segments.csv" --header "${OUT}/headers/web/port/web_segment_symbols.h"
FLAGS=(
  -std=gnu11 -O0 -g0 -c -ffunction-sections -fdata-sections
  -D_LANGUAGE_C -DPLATFORM_N64=0 -DPLATFORM_GC=0 -DPLATFORM_IQUE=0 -DPLATFORM_WEB=1 -DWEB_PORT_EXTERNAL_AUDIO_MGR=1 -DWEB_PORT_HAS_SEGMENT_SYMBOLS=1
  -DOOT_VERSION=14 -DDEBUG_FEATURES=0 -DNDEBUG -DNON_MATCHING -DAVOID_UB
  -DF3DEX_GBI_2 -DF3DEX_GBI_PL -DGBI_DOWHILE -DLIBULTRA_VERSION=73 -DLIBULTRA_PATCH=0
  -I"${OUT}/headers" -I"${OUT}/generated_headers" -I"${OUT}/asset_stubs" -I"${ROOT}/include" -I"${ROOT}/include/libc" -I"${ROOT}"
  -include "${ROOT}/web/port/web_compat.h"
  -Wno-unknown-pragmas -Wno-incompatible-library-redeclaration
)
SOURCES=(
  # Original execution path and game states
  src/code/main.c
  src/code/irqmgr.c
  src/code/sched.c
  src/code/graph.c
  src/code/game.c
  src/code/z_debug.c
  src/code/z_prenmi_buff.c
  src/code/title_setup.c
  src/code/z_DLF.c
  src/code/z_effect_soft_sprite.c
  src/code/z_effect.c
  src/code/z_play.c
  src/code/z_scene.c
  src/code/z_room.c
  src/code/z_actor.c
  src/overlays/gamestates/ovl_title/z_title.c
  src/overlays/gamestates/ovl_opening/z_opening.c
  src/overlays/gamestates/ovl_select/z_select.c
  src/overlays/gamestates/ovl_file_choose/z_file_choose.c
  src/overlays/gamestates/ovl_file_choose/z_file_copy_erase.c
  src/overlays/gamestates/ovl_file_choose/z_file_nameset.c

  # Original game data and support routines used by those states
  src/code/z_common_data.c
  src/code/z_sram.c
  src/code/sys_matrix.c
  src/code/TwoHeadArena.c
  src/code/TwoHeadGfxArena.c
  src/code/gfxalloc.c
  src/libu64/gfxprint.c
  src/libu64/mtxuty-cvt.c
  src/buffers/gfxbuffers.c
  src/buffers/zbuffer.c
  src/code/z_skin_matrix.c
  src/code/z_malloc.c
  src/code/z_view.c
  src/code/z_rcp.c
  src/code/z_lib.c
  src/code/z_memory_utils.c
  src/code/sys_math.c
  src/code/sys_math_atan.c
  src/code/object_table.c
  src/code/z_scene_table.c
  src/libc64/math64.c
  src/libc64/qrand.c
  src/libc64/sleep.c
  src/libultra/libc/xprintf.c
  src/libultra/libc/xlitob.c
  src/libultra/libc/xldtob.c
  web/port/fp_web.c
  src/libu64/logseverity_gc.c
  src/libc64/aprintf.c
  src/libu64/rcp_utils.c
  src/libu64/load_gc.c
  src/libu64/loadfragment2_gc.c
  src/libu64/relocation_gc.c
  src/code/gamealloc.c
  src/code/speed_meter.c
  src/code/z_viscvg.c
  src/code/z_viszbuffer.c
  src/code/z_vismono.c
  src/code/z_vimode.c
  src/code/z_rumble.c
  src/code/sys_rumble.c
  src/audio/game/sfx.c
  src/audio/game/data.c
  # Original game-side audio APIs; the browser keeps Audio_Update silent until
  # the audio task/RSP backend is implemented, so rename those two functions.
  src/audio/game/general.c
  src/audio/game/sequence.c
  src/audio/game/session_config.c
  src/audio/internal/data.c
  src/audio/internal/load.c
  src/audio/internal/thread.c
  src/libu64/debug.c

  # Static web tables and browser platform adapters
  web/port/z_game_dlftbls_web.c
  web/port/z_actor_dlftbls_web.c
  web/port/z_effect_soft_sprite_dlftbls_web.c
  src/boot/viconfig.c
  src/boot/yaz0.c
  src/libultra/io/vimodentsclan1.c
  src/libultra/io/vimodepallan1.c
  src/libultra/io/vimodefpallan1.c
  src/libultra/io/vimodempallan1.c
  src/libu64/runtime.c
  src/libu64/stackcheck.c
  src/libc64/malloc.c
  src/libc64/__osMalloc_gc.c
  src/libu64/pad.c
  src/libu64/padsetup.c
  web/port/sys_cfb_web.c
  web/port/audio_mgr_web.c
  web/port/cache_web.c
  web/port/ss_sram_web.c
  web/port/os_timer_web.c
  web/port/sys_ucode_web.c
  web/port/fault_web.c
  web/port/dma_mgr_web.c
  web/port/web_message_tables_web.c
  web/port/rom_web.c
  web/port/os_thread_web.c
  web/port/os_mesg_web.c
  web/port/os_vi_web.c
  web/port/os_sp_web.c
  web/port/rsp_gbi_web.c
  web/port/padmgr_web.c
  web/port/web_game_entry.c
)
# Compile every original overlay implementation (actors, effects, misc and
# gamestates). The web overlay tables reference the real profile records;
# omitting them leaves missing game logic and unresolved profile symbols.
declare -A SOURCE_SEEN=()
for source in "${SOURCES[@]}"; do
  SOURCE_SEEN["$source"]=1
done
while IFS= read -r source; do
  [[ "$source" == *.inc.c ]] && continue
  # When an MQ-specific companion exists, it defines the same global tables
  # with MQ map/scene data. Compile that variant only for gc-eu-mq.
  if [[ "$source" != *_mq.c && -f "${source%.c}_mq.c" ]]; then
    continue
  fi
  if [[ -z "${SOURCE_SEEN[$source]+present}" ]]; then
    SOURCES+=("$source")
    SOURCE_SEEN["$source"]=1
  fi
done < <(find src/overlays -type f -name '*.c' | sort)

# Add the remaining original game-core units, excluding only files replaced by
# browser platform adapters or tables already supplied by the web target.
# Original libultra graphics utility implementations, excluding the S2DEX
# microcode-dependent helper which is not used by the software RSP path.
for source in src/libultra/gu/*.c; do
  if [[ -z "${SOURCE_SEEN[$source]+present}" ]]; then
    SOURCES+=("$source")
    SOURCE_SEEN["$source"]=1
  fi
done

for source in src/code/*.c; do
  case "$source" in
    *.inc.c|src/code/z_actor_dlftbls.c|src/code/z_effect_soft_sprite_dlftbls.c|src/code/z_game_dlftbls.c|src/code/sys_cfb.c|src/code/padmgr.c|src/code/fault_n64.c|src/code/fault_gc.c|src/code/fault_gc_drawer.c|src/code/z_ss_sram.c|src/code/sys_ucode.c|src/code/audio_stop_all_sfx.c)
      continue
      ;;
  esac
  if [[ -z "${SOURCE_SEEN[$source]+present}" ]]; then
    SOURCES+=("$source")
    SOURCE_SEEN["$source"]=1
  fi
done

for source in "${SOURCES[@]}"; do
  object="${OUT}/objects/${source%.c}.o"
  mkdir -p "$(dirname "$object")"
  echo "WASM bootstrap source: ${source}"
  compile_source="${ROOT}/${source}"
  compile_flags=("${FLAGS[@]}")
  generated_source="${OUT}/generated_sources/${source}"
  if [[ -f "$generated_source" ]]; then
    compile_source="$generated_source"
    compile_flags+=(-I"$(dirname "${ROOT}/${source}")")
  fi
  if [[ "$source" == "src/audio/game/general.c" ]]; then
    compile_flags+=(-DAudio_Update=WebAudio_Original_Update -DAudio_SetSoundOutputMode=WebAudio_Original_SetSoundOutputMode)
  fi
  emcc "${compile_flags[@]}" "$compile_source" -o "$object"
done

# Each original overlay keeps its original C logic and static-array symbols;
# the temporary source copy only provides zeroed compile-time initializers.
# Before Main starts, generated loaders overwrite those arrays from the ROM.
loader_source="${OUT}/generated_sources/web/port/web_overlay_asset_loaders.c"
loader_object="${OUT}/objects/web/port/web_overlay_asset_loaders.o"
mkdir -p "$(dirname "$loader_object")"
emcc "${FLAGS[@]}" "$loader_source" -o "$loader_object"

echo "Original startup, game-state, scene, save, matrix, overlay and browser adapter units compile to wasm32 objects. Overlay static assets are loaded from the matching local ROM before the original game starts."
ls -lh "$OUT"
