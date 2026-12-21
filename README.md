# Cube Solver

A fast multi-puzzle speedcube solver with a C++20 core, a command-line
interface, and a static web app compiled from the same core to WebAssembly.

- **Web app (GitHub Pages):** https://micpilar.github.io/cube-solver/
- **Implemented puzzles:** 3×3×3 and Square-1. The shared puzzle registry also
  publishes the full planned matrix (2×2, 4×4, NxN, Skewb, Clock, Megaminx,
  Pyraminx, FTO), exposed as disabled entries with status and method names in
  the CLI, WASM and web UI.
- **3×3×3 methods:** Optimal (two-phase Kociemba), CFOP with deep last-layer
  subset customisation, Roux, ZZ, Petrus, and blindfolded (Old Pochmann and
  M2/OP).
- **Square-1 methods:** Vandenbergh and Lin (both graduated from beta).
  Planned future advanced methods are flagged `beta` in CLI output, JSON and
  the web UI until full soak coverage passes (`MULTI_PUZZLE_PLAN.md`); no
  currently implemented method is beta.
- **Stop anywhere:** stop after any stage, or solve a single selected stage
  with precondition validation.
- **White-bottom default:** CFOP, Roux, ZZ and Petrus solve in a white-bottom
  engine frame by default (white cross, left block, EOLine or 2×2×2 on the
  white bottom), and the 3D view shows white on the bottom. Neutrality choices
  are White (fixed), White-Yellow (opposite) and Full CN (all 24 orientations).
- **Multi-solution search:** Off, Normal (up to 4 early-stage candidates) and
  Extended (up to 8) try alternative and deliberately non-optimal crosses /
  blocks / lines, complete each through the rest of the plan, and keep the
  shortest verified full solution.
- **Live progress everywhere:** nodes, nodes/s, depth/bound, table progress,
  elapsed time, current stage, and cancel support.
- **Verified output:** every stage and final solution is checked against the
  physical cube state before it is reported.
- **License:** MIT. See `THIRD_PARTY_NOTICES.md` for algorithm-data attribution.
- **Multi-puzzle roadmap:** see `MULTI_PUZZLE_PLAN.md` for the registry,
  method matrix, beta policy, phase status and acceptance criteria.

## Web app

The page is a plain static site (no COOP/COEP headers required). The shared C++
core is compiled to single-threaded WebAssembly and runs inside a Web Worker,
so the UI stays responsive while long searches stream progress and can be
cancelled.

- **Registry-driven puzzle selector:** 3×3×3 and Square-1 are implemented;
  planned puzzles and their methods are listed disabled with status/method
  labels from the shared registry. Methods flagged `beta` in the registry show
  a visible `BETA` badge in the method tabs and result summary; all implemented
  3×3×3 and Square-1 methods are out of beta.
- **Interactive 3D views:** the 3D cube (white-bottom default, drag to orbit,
  paint stickers with a colour palette) and a 3D Square-1 (orbit, wedge
  pieces, twist/slash animations) both drive state preview and solution
  playback. Every puzzle has a `PuzzleView` implementation.
- **Playback and controls:** apply a scramble, reset to the puzzle's solved
  state, generate a random scramble, and watch the solution play back move by
  move (without colour flashing) with play/pause, step, scrubbing, speed
  control, and per-stage "Play" buttons.
- **Secondary text input:** WCA scramble notation or canonical state input
  (3×3: 54-character facelets in URFDLB order, colour aliases W/Y/G/O accepted;
  Square-1: 25-character canonical slot state, or `(x,y)/` scramble from
  solved).
- **Method builder:** method tabs, contextual options, resolved-plan preview,
  stop-after picker, single-stage picker (with precondition validation), and
  3×3 colour neutrality, multi-solution search depth, optimal mode/metric, BLD
  edge method, custom last-layer chains.
- **Progress dashboard:** stage rail, phase, nodes, speed, depth/bound, table
  loading, elapsed timer, and a Cancel button.
- **Result view:** verified badge, totals (HTM/QTM/moves for 3×3; moves for
  Square-1), stage cards with algorithm, case, fallback notes, timings,
  per-stage copy, and clipboards for full solution/stages. Blindfolded solves
  add Speffz edge/corner memo, parity and grouped execution with
  setup/algorithm/undo.

### Run the web app locally

Requirements: Node.js 20+, and Emscripten (emsdk) on `$PATH` or at
`~/emsdk/upstream/emscripten/em++` for rebuilding the WASM module.

```bash
tools/build_wasm.sh                 # builds web/public/wasm/cube_solver.{js,wasm}
cd web
npm ci
npm run dev                         # dev server at http://localhost:5173/cube-solver/
# or
npm run build && npm run preview    # production build served at /cube-solver/
```

Tests:

```bash
cd web
npm run test:wasm                   # Node smoke test over the WASM bridge (39 checks)
npx playwright install chromium     # once, if not already installed
npm run test:e2e                    # Playwright browser tests (16 specs)
```

The WASM build is emitted into `web/public/wasm/` (ignored by git) and is built
automatically by the Pages workflow. In the web worker the optimal modes use
400,000-node work slices; generated tables stay in WASM memory for the lifetime
of the page, so warm solves are sub-millisecond for layer methods and
milliseconds for optimal search.

## C++ CLI

Requirements: CMake ≥ 3.20, a C++20 compiler. No third-party runtime libraries.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The binary is `build/cube-solver`.

### Examples

```bash
# CFOP (HTML default), human output with live TTY progress
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2"

# JSON result, no progress noise; reads scramble from stdin with '-'
echo "R U R' U' F2 L D B' R2 U2" | ./build/cube-solver solve - --method roux --json --progress none

# Facelet input (URFDLB, 54 chars)
./build/cube-solver solve --facelets UDRUUBFLBDLBURLBRLUDRUFRRBDDULDDFFRDLFRDLLUBFUFBFBRFBL --method zz --json

# Optimal: fast (first solution) vs proven optimal, HTM/QTM
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --method optimal --optimal-mode fast
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --method optimal --optimal-mode optimal --metric qtm --json

# Deep CFOP subsets and custom chains
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --method cfop --ll-plan coll_epll
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --method cfop --ll-plan custom --custom-chain "eoll,ocll,cpll,epll"

# Stop after any stage; single-stage solve with precondition checks
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --stop-after f2l
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --single-stage cross

# Neutrality labels/aliases and multi-solution search depth
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --neutrality white-yellow --json
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --method cfop --search-depth extended
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --method roux --search-depth normal

# Blindfolded (Speffz memo + grouped execution)
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --method bld --bld-edges m2
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --method bld --bld-edges op

# JSONL progress events on stderr + final JSON on stdout
./build/cube-solver solve "R U R' U' F2 L D B' R2 U2" --method optimal --jsonl

# Inspect/clear the Kociemba table cache
./build/cube-solver tables status --json
./build/cube-solver tables build --json
./build/cube-solver tables clear --json

# Puzzle registry (machine-readable matrix of implemented/planned puzzles and beta flags)
./build/cube-solver puzzles
./build/cube-solver puzzles --json

# Square-1: scramble solve, canonical state input, Lin, single-stage precondition
./build/cube-solver solve --puzzle sq1 "(-2,-1)/(3,0)/(-4,-3)/"
./build/cube-solver solve --puzzle sq1 --method lin --state 22566799adde00bbc1ff83440 --json
./build/cube-solver solve --puzzle sq1 "(-2,-1)/(3,0)/(-4,-3)/" --single-stage co
./build/cube-solver validate --puzzle sq1 001223445667899abbcddeff1
```

Other commands: `puzzles [--json]` prints the shared puzzle registry;
`methods [--json] [--puzzle NAME] [--size N]` prints the machine-readable
registry of methods, stages, options and single-stage IDs; `validate
[INPUT] [--json]` checks a scramble or state for any puzzle; `version` prints
the version. `--puzzle NAME` (default `3x3`) selects the puzzle by id or alias;
`--state STR` passes a canonical state; for NxN, `--size N` (any integer
`N >= 2`, no fixed cap) selects the size and is routed by the registry.

### Options

| Option | Meaning |
|---|---|
| `-m, --method NAME` | 3×3: `optimal`, `cfop` (default), `roux`, `zz`, `petrus`, `bld`; Square-1: `vandenbergh` (default), `lin` |
| `--puzzle NAME` | Puzzle id or alias (default `3x3`); planned puzzles report their planned status |
| `--state STATE` | Canonical puzzle state (3×3: 54 facelets; Square-1: 25-char slot state) |
| `--size N` | NxN size (`N >= 2`, arbitrary); required for `--puzzle nxn` |
| `--stop-after STAGE` | Stop after that plan stage (stage IDs come from `methods --json` or the plan) |
| `--single-stage STAGE` | Solve only that stage if its preconditions hold; conflicts with `--stop-after` |
| `--neutrality MODE` | `white`/`fixed` (white-bottom only, default), `white-yellow`/`opposite`/`wy`, or `full-cn`/`full`/`cn` (CFOP/Roux/ZZ/Petrus). Canonical JSON names stay `fixed`, `opposite`, `full` with display labels White, White-Yellow, Full CN. |
| `--search-depth LEVEL` | `off` (one solution), `normal` (default; up to 4 early-stage candidates) or `extended` (up to 8); aliases `--multi-solution`, `--solutions`; numeric 0/1/2 accepted (CFOP/Roux/ZZ/Petrus) |
| `--ll-plan NAME` | `oll_pll` (default), `coll_epll`, `ollcp_epll`, `zbll`, `zbls_zbll`, `wv`, `vhls`, `custom` |
| `--oll-looks N`, `--pll-looks N` | 1 or 2 looks for `oll_pll` |
| `--custom-chain LIST` | Comma-separated stages for `--ll-plan custom` (must end with `pll`, `epll` or `zbll`) |
| `--zz-cross` | Build EOCross instead of EOLine |
| `--roux-eolr` | Combined EOLR stage instead of split LSE 4a/4b |
| `--roux-right-block` | Use the right-hand block frame |
| `--metric METRIC` | `htm` (default) or `qtm` for optimal |
| `--optimal-mode MODE` | `fast` (default) or `optimal` (proven optimal); alias `--mode` |
| `--bld-edges EDGES` | `m2` (default; M2 edges + OP corners) or `op` (Old Pochmann edges + corners) |
| `--time-limit-ms N`, `--node-limit N` | Resource limits (0 = unlimited) |
| `--threads N` | Accepted for compatibility; solver is single-threaded |
| `--scramble ALG`, `--facelets STR`, `-` | Input selection (positional scramble also accepted) |
| `--json`, `--jsonl`, `--progress MODE`, `--no-progress` | Output and progress control (`auto`, `tty`, `jsonl`, `none`) |
| `--cache-dir DIR`, `--no-cache` | Kociemba table cache location (default `~/.cache/cube-solver`) and opt-out |

Exit codes: `0` success, `2` usage/configuration/precondition error, `3` invalid
input or cube state, `4` solve failure / cancel / limit reached.

### JSON result schema

`solve --json` prints one object: `ok`, `exitCode`, `method`, `neutrality`,
`neutralityLabel`, `searchDepth`, `singleStage`, `stopAfter`, `inputFacelets`,
`verified`, `solved`, `complete`, `htm`, `qtm`, `stm`, `moveCount`, `elapsedMs`,
`nodes`, `solutionsFound`, `nodesPerSec`, `solution`, `plan` (stage objects),
`stages` (array with `index`, `id`, `name`,
`alg`, `moves`, `moveCount`, `htm`, `qtm`, `case`, `fallback`, `note`, `nodes`,
`elapsedMs`), and for BLD a `bld` object with `method`, `memo`, `edgeMemo`,
`cornerMemo`, `edgeLetters`, `cornerLetters`, `parity`, `groups`. Errors return
`{"ok":false,"error":...,"exitCode":N}`. `--jsonl`/`--progress jsonl` streams
`{"type":"progress",...}` objects on stderr while the final result goes to
stdout.

For non-3×3 puzzles, `solve --json` emits the shared generic result schema:
`ok`, `exitCode`, `puzzle`, `method`, `methodName`, `beta`, `singleStage`,
`stopAfter`, `inputState`, `verified`, `solved`, `complete`, `htm`, `qtm`,
`stm`, `moveCount`, `elapsedMs`, `nodes`, `solutionsFound`, `nodesPerSec`,
`solution`, `plan` and `stages` (with `index`, `id`, `name`, `alg`, `moves`,
`moveCount`, `htm`, `qtm`, `case`, `fallback`, `note`, `nodes`, `elapsedMs`).
For example, Square-1 `htm`, `qtm` and `moveCount` are equal because each
twist `(x,y)` and each `/` counts as one move. The 3×3 JSON schema is
unchanged from earlier releases.

For non-3×3 inputs, `--facelets` remains 3×3-only; use the puzzle's WCA
scramble notation or `--state`. `--json` errors return
`{"ok":false,"error":...,"exitCode":N}`. The result includes `"beta":false`
for all currently implemented 3×3×3 and Square-1 methods; any future method
still flagged `beta` in the registry carries `"beta":true` and is labelled
`(beta)` in human output.

## Methods and subsets

| Method | Stages / options |
|---|---|
| **Optimal** | Two-phase Kociemba; `fast` (first solution) and `optimal` (proven optimal); HTM/QTM. Progress includes table build and search bound/depth/nodes. |
| **CFOP** | Cross → F2L → last layer. LL plans: `oll_pll` (1/2-look OLL and PLL), `coll_epll`, `ollcp_epll`, `zbll`/`zbls_zbll` (F2L-1 → ZBLS → ZBLL), `wv` (EOCross → F2L-1 → WVLS → PLL), `vhls` (F2L-1 → VHLS → COLL → EPLL), `custom` chains. Neutrality White/White-Yellow/Full CN; multi-solution cross search. |
| **Roux** | FB → SB → CMLL → LSE (4a EO, 4b UL/UR, 4c L4E), or EOLR (combined EO+UL/UR) → L4E; optional right-block frame; White/White-Yellow/Full CN neutrality; multi-solution FB search. LSE tracks the centre frame. |
| **ZZ** | EOLine or EOCross → EO-preserving F2L → last-layer plans (same `--ll-plan` choices, including WV and direct ZBLL after F2L). White/White-Yellow/Full CN neutrality; multi-solution EOLine/EOCross search. |
| **Petrus** | 2×2×2 → 2×2×3 → EO → (cross edge + F2L-1 for advanced LL) → F2L → last layer. White/White-Yellow/Full CN neutrality; multi-solution 2×2×2 search. |
| **BLD** | Old Pochmann corners with either Old Pochmann (T-perm) edges or M2 edges; Speffz letter scheme; edge/corner memo, parity handling, flip/twist cycles, cycle breaks and grouped setup/alg/undo execution. |

White-bottom is the default frame for CFOP, ZZ, Petrus and Roux (left block;
the optional right-block frame is also white-bottom); Optimal and BLD keep the
fixed standard URFDLB frame. With `--search-depth normal|extended` the engine
enumerates alternate early-stage solutions (including non-optimal ones), runs
all remaining stages and final verification for each candidate, and reports the
shortest verified solution together with `solutionsFound`. Stop-after and
single-stage plans use the same frame and search-depth semantics.

## Square-1

Square-1 is implemented end to end in the same core, CLI, WASM bridge and web
app.

- **State:** a two-layer 24-slot ring — top slots `0..11` and bottom slots
  `12..23` — with a slice bit (`1` solved slice orientation, `0` flipped).
  Corners occupy adjacent 2-slot pieces and edges occupy single slots. The
  canonical state is 25 lowercase hex digits (24 slot digits + slice bit); the
  solved state is `001223445667899abbcddeff1`. The two 12-slot layer shapes
  (top/bottom corner-start masks) plus slice bit are used for cubeshape search.
- **Notation:** WCA-style `(x,y)/`. `(x,y)` rotates the top layer by `x` slots
  and the bottom by `y` slots (30° per slot in the engine's positive ring
  direction; signed values are modular); `/` flips the slice. A `/` is legal
  only when no corner crosses either cut plane. Parsers accept optional
  whitespace and either a scramble applied to solved or a canonical state.
- **Methods:** Vandenbergh runs Cubeshape → Corner Orientation (CO) →
  Edge Orientation (EO) → Corner Permutation (CP) → Edge Permutation (EP). Lin
  runs Cubeshape → Orient Both Layers (OBL) → Permute Both Layers (PBL). Both
  passed the full beta-graduation coverage (including the 10,000-state CI soak
  per method and 200,000-state nightly soak; see `MULTI_PUZZLE_PLAN.md`), so
  neither is beta-labelled. Single-stage solves validate the stage
  precondition at the start and report a precondition error otherwise.
- **Metrics:** each twist token and each slice token counts as one move, so
  `htm`, `qtm` and `moveCount` currently match.
- **Random scrambles:** deterministic full random-state generation samples a
  uniform cut-free state (one of the 3,678 layer-shape pairs, random corner and
  edge permutations, and a random slice bit) and solves it with a two-phase
  cubeshape/parity plus permutation search. Scrambles are simplified WCA
  `(x,y)/` sequences with cstimer-comparable length and search depth; the
  public `length` argument is accepted for API compatibility but does not
  truncate the full random-state scramble.
- **Playback and 3D view:** the web app renders an interactive 3D Square-1
  with orbit controls, shape animation and move playback; random scrambles
  are generated deterministically from the shared core.
- **Algorithm source:** Square-1 transition macros and tables are derived,
  verified in-repo by the move engine and exhaustive closure tests; no
  third-party GPL code or data is copied.

Subset pipelines automatically insert required setup stages (for example EOLL
before COLL, or EOCross before WV in CFOP) and fall back cleanly with a note if
a case is not in a table. Single-stage mode validates preconditions up front
for all exposed stage IDs: `cross`, `f2l`, `f2l3`, `f2l_last`, `f2l_last_eo`,
`eoll`, `ocll`, `oll`, `cpll`, `epll`, `pll`, `coll`, `ollcp`, `zbls`, `vhls`,
`wv`, `zbll`, `eoline`, `eocross`, `zzf2l`, `fb`, `sb`, `cmll`, `lse_eo`,
`lse_ulur`, `lse_l4e`, `p222`, `p223`, `petrus_eo`, `petrus_crossedge`,
`petrus_f2l`, `optimal`, `bld`.

### Scope and limits (v1)

- Implemented puzzles: 3×3×3 and Square-1; planned puzzle entries (2×2, 4×4,
  NxN, Skewb, Clock, Megaminx, Pyraminx, FTO) are present in the registry and
  disabled until their phases land. CLI only on native platforms (no native
  GUI); web app is the graphical interface.
- No 1LLL set in v1. No 3-style blindfolded solver.
- No scramble generator or timer bundled in the CLI (random scrambles are
  available through the WASM/web interface and deterministic helpers in tests).
- Planned future advanced methods keep their registry `beta` flags until they
  pass the full soak policy in `MULTI_PUZZLE_PLAN.md`; every implemented
  3×3×3 and Square-1 method is fully graduated (not beta).
- WebAssembly build is single-threaded (works on plain GitHub Pages without
  SharedArrayBuffer). Kociemba tables are cached in memory in the browser and in
  a binary file (`kociemba_dist_v1.bin`, magic/version/checksum verified) for
  the CLI.
- Standard algorithm tables come from the pinned MIT Alg-Trainer dataset,
  re-validated case-by-case by the engine. All 88 raw WVLS entries verify; one
  alternative written for the mirrored last-slot frame is conjugated about U
  into the canonical front-right frame and verified as an FL-1 alternative.

## Architecture

```
include/cube/          public headers (model, search, methods, algs, pipeline, report, puzzle/sq1)
src/core/              cube model, facelets, move engine, notation, puzzle/method registry
src/solvers/           Kociemba, algorithm lookup tables, stage solvers, BLD, pipeline,
                       report JSON, generic PuzzleSession + Cube3Adapter, Square-1 session
src/sq1/               Square-1 state, WCA notation, validation, shape/move algebra and solver
src/generated/         generated algorithm data (Alg-Trainer extraction, own ZZ F2L search)
src/cli/               CLI (solve/puzzles/methods/validate/tables/version, human + JSON + JSONL)
src/wasm/              flat C ABI bridge (plain C exports, single-threaded, puzzle-aware)
web/                   Vite + TypeScript + Three.js app; Web Worker owns WASM
third_party/           vendored Alg-Trainer dataset + MIT licence
tools/                 WASM build script, Alg-Trainer extractor, ZZ F2L generator
tests/                 C++ unit/pipeline/Square-1/generic-session tests, CLI shell suite
bench/                 native + WASM benchmark tools and results
```

The CLI and WASM bridge drive the generic `PuzzleSession` interface: the
existing 3×3 `SolveSession` is wrapped by `Cube3Adapter` without changing its
solver or legacy JSON, and Square-1 implements `PuzzleSession` directly. The
shared `PuzzleRegistry` (`cs_puzzles_json`, `puzzles --json`, worker ready
message) is the single source of truth for implemented/planned status, beta
flags, stages, options and aliases. WASM adds `cs_puzzles_json`,
`cs_parse_puzzle_scramble` and `cs_random_scramble`; existing `cs_*` calls
retain 3×3 semantics, and generic configs set `puzzle=`. The web worker posts
progress at most every ~55 ms and handles `parse`, `plan`, `solve`, and
`cancel` messages; the 3D cube/Square-1 views and playback use local
TypeScript move engines for instant feedback, while the WASM core remains the
solving and validation authority.

## Testing and benchmarks

```bash
# C++ suites (cube model, Kociemba, algorithm tables, BLD, full pipeline presets, CLI)
ctest --test-dir build --output-on-failure

# WASM smoke test
cd web && npm run test:wasm

# Browser E2E (build first: tools/build_wasm.sh && cd web && npm run build)
cd web && npm run test:e2e

# Randomized end-to-end soak (default 2000 states; not part of default CTest)
./build/soak_tests --states 2000

# Benchmarks (writes a markdown report using bench/scrambles.txt)
python3 bench/bench.py --trials 20 --output bench/RESULTS.md
```

See `bench/RESULTS.md` for measured numbers, `PLAN.md` for the completed 3×3×3
plan, and `MULTI_PUZZLE_PLAN.md` for the multi-puzzle roadmap and phase
status.
