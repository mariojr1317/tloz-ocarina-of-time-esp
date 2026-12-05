#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="${ROOT}/build/web-game-bootstrap-probe"
mkdir -p "$OUT"
FLAGS=(
  -std=gnu11 -O0 -g0 -c
  -D_LANGUAGE_C -DPLATFORM_N64=0 -DPLATFORM_GC=1 -DPLATFORM_IQUE=0 -DPLATFORM_WEB=1
  -DOOT_VERSION=14 -DDEBUG_FEATURES=0 -DNDEBUG -DNON_MATCHING -DAVOID_UB
  -DF3DEX_GBI_2 -DF3DEX_GBI_PL -DGBI_DOWHILE -DLIBULTRA_VERSION=73 -DLIBULTRA_PATCH=0
  -I"${ROOT}/include" -I"${ROOT}/include/libc" -I"${ROOT}"
  -include "${ROOT}/web/port/web_compat.h"
  -Wno-unknown-pragmas -Wno-incompatible-library-redeclaration
)
SOURCES=(
  src/code/main.c
  src/code/irqmgr.c
  src/code/sched.c
  src/code/graph.c
  src/code/game.c
  src/code/z_debug.c
  src/code/z_prenmi_buff.c
  src/code/title_setup.c
  src/code/z_game_dlftbls.c
  src/overlays/gamestates/ovl_title/z_title.c
  src/overlays/gamestates/ovl_opening/z_opening.c
  src/overlays/gamestates/ovl_select/z_select.c
  src/overlays/gamestates/ovl_file_choose/z_file_choose.c
  src/overlays/gamestates/ovl_file_choose/z_file_copy_erase.c
  src/overlays/gamestates/ovl_file_choose/z_file_nameset.c
  src/overlays/gamestates/ovl_file_choose/z_file_nameset_data.c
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
  web/port/fault_web.c
  web/port/dma_mgr_web.c
  web/port/rom_web.c
  web/port/os_thread_web.c
  web/port/os_mesg_web.c
  web/port/os_vi_web.c
  web/port/os_sp_web.c
  web/port/rsp_gbi_web.c
  web/port/padmgr_web.c
  web/port/web_game_entry.c
)
for source in "${SOURCES[@]}"; do
  object="${OUT}/$(basename "${source%.c}").o"
  echo "WASM bootstrap source: ${source}"
  emcc "${FLAGS[@]}" "${ROOT}/${source}" -o "$object"
done
echo "Original Main and first browser platform adapters compile to wasm32 objects:"
ls -lh "$OUT"
