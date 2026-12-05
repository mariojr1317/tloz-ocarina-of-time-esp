#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="${ROOT}/build/web-main-probe"
mkdir -p "$OUT"
FLAGS=(
  -std=gnu11 -O0 -g0 -c
  -D_LANGUAGE_C
  -DPLATFORM_N64=0 -DPLATFORM_GC=0 -DPLATFORM_IQUE=0 -DPLATFORM_WEB=1
  -DOOT_VERSION=14 -DDEBUG_FEATURES=0 -DNDEBUG
  -DNON_MATCHING -DAVOID_UB -DF3DEX_GBI_2
  -DLIBULTRA_VERSION=73 -DLIBULTRA_PATCH=0
  -I"${ROOT}/include" -I"${ROOT}/include/libc" -I"${ROOT}"
  -include "${ROOT}/web/port/web_compat.h"
  -Wno-unknown-pragmas
)
SOURCES=(
  src/code/main.c
  src/code/irqmgr.c
  src/code/sched.c
  src/code/graph.c
)
for source in "${SOURCES[@]}"; do
  object="${OUT}/$(basename "${source%.c}").o"
  echo "WASM source probe: ${source}"
  emcc "${FLAGS[@]}" "${ROOT}/${source}" -o "$object"
done
echo "Central game modules compile as wasm32 objects:"
ls -lh "$OUT"
