#!/usr/bin/env bash
# Builds the shared C++ core + C ABI bridge to WebAssembly.
# Usage: tools/build_wasm.sh [OUTPUT_DIR]   (default: web/public/wasm)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="${1:-$ROOT/web/public/wasm}"
EMXX="${EMXX:-$HOME/emsdk/upstream/emscripten/em++}"
if [ ! -x "$EMXX" ]; then
  if command -v em++ >/dev/null 2>&1; then EMXX="$(command -v em++)"; else
    echo "error: em++ not found (set EMXX or activate emsdk)" >&2
    exit 1
  fi
fi
mkdir -p "$OUT"

EXPORTS='["_malloc","_free","_cs_version","_cs_describe_methods_json","_cs_puzzles_json","_cs_last_error","_cs_plan_json","_cs_parse_scramble","_cs_parse_puzzle_scramble","_cs_parse_puzzle_scramble_size","_cs_random_scramble","_cs_random_scramble_size","_cs_parse_facelets","_cs_start","_cs_step","_cs_cancel","_cs_free","_cs_progress_json","_cs_result_json"]'
RUNTIME='["UTF8ToString","stringToUTF8","lengthBytesUTF8","HEAPU8"]'

"$EMXX" -O3 -flto -std=c++20 -I"$ROOT/include" \
  "$ROOT/src/core/cube.cpp" \
  "$ROOT/src/core/moves.cpp" \
  "$ROOT/src/solvers/kociemba.cpp" \
  "$ROOT/src/solvers/algs.cpp" \
  "$ROOT/src/solvers/methods.cpp" \
  "$ROOT/src/solvers/bld.cpp" \
  "$ROOT/src/solvers/pipeline.cpp" \
  "$ROOT/src/solvers/report.cpp" \
  "$ROOT/src/solvers/puzzle_session.cpp" \
  "$ROOT/src/core/puzzle_registry.cpp" \
  "$ROOT/src/sq1/sq1.cpp" \
  "$ROOT/src/sq1/sq1_solver.cpp" \
  "$ROOT/src/nxn/nxn.cpp" \
  "$ROOT/src/nxn/nxn_model.cpp" \
  "$ROOT/src/solvers/cube2_solver.cpp" \
  "$ROOT/src/solvers/nxn_solver.cpp" \
  "$ROOT/src/generated/algs_data.cpp" \
  "$ROOT/src/generated/zz_f2l_data.cpp" \
  "$ROOT/src/wasm/bridge.cpp" \
  --no-entry \
  -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=createCubeModule \
  -sENVIRONMENT=web,worker,node \
  -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=67108864 -sSTACK_SIZE=1048576 \
  -sEXPORTED_FUNCTIONS="$EXPORTS" \
  -sEXPORTED_RUNTIME_METHODS="$RUNTIME" \
  -sFILESYSTEM=1 \
  -o "$OUT/cube_solver.js"

echo "Built $OUT/cube_solver.js + cube_solver.wasm"
ls -lh "$OUT/cube_solver.js" "$OUT/cube_solver.wasm"
