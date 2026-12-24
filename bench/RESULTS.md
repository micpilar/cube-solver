# Cube Solver benchmark

- Date: 2026-12-18
- Host: Intel(R) Core(TM) i7-1065G7 CPU @ 1.30GHz, 8 logical cores, Linux 7.3.9-1-cachyos (x86_64)
- Native compiler: g++ (GCC) 16.2.1 20261122
- Emscripten: emcc (Emscripten gcc/clang-like replacement + linker emulating GNU ld) 7.0.5 (8a4769663e53a3b44b1da03809cb079b45e032a4)
- Node: v26.15.0
- Main suite: 20 random 22-move scrambles (`bench/scrambles.txt`) for 16 method presets + Optimal Fast HTM.
- Proven suite: 8 random 8-move scrambles (`bench/scrambles_short.txt`) for Optimal Proven HTM/QTM (short states keep proof search time bounded).
- Multi-solution search: default Normal depth (up to 4 early-stage candidates) for CFOP, Roux, ZZ and Petrus.

Native runs in-process via `build/bench_native`; WASM runs in-module via `bench/wasm_bench.mjs` with the module loaded once. `first` is the first trial of that method in the process (includes lazy table builds); `median`/`p95` are over all trials. CLI numbers are fresh-process wall times for `cube-solver solve ... --json` and include process startup and per-process lazy tables.

- WASM module load: 7.5 ms; cold Kociemba tables: 4,031,685 states.
- Cold Kociemba table build via CLI (`tables build`): 204 ms reported, 206 ms wall, cache file 4,031,721 bytes.

## In-process native vs WASM: main presets

| Preset | Native first | Native median | Native p95 | WASM first | WASM median | WASM p95 | Avg HTM | Avg nodes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| CFOP OLL->PLL | 1.89 | 0.09 | 0.14 | 11.4 | 0.41 | 4.42 | 56.5 | 0 |
| CFOP 2-look LL | 0.93 | 0.13 | 0.31 | 3.39 | 0.45 | 0.85 | 65.2 | 0 |
| CFOP COLL->EPLL | 0.46 | 0.13 | 0.20 | 1.74 | 0.43 | 1.28 | 58.5 | 0 |
| CFOP OLLCP->EPLL | 1.43 | 0.11 | 0.23 | 4.72 | 0.23 | 0.55 | 53.8 | 0 |
| CFOP ZBLS->ZBLL | 3.66 | 0.08 | 0.15 | 5.40 | 0.26 | 0.82 | 49.4 | 0 |
| CFOP WV->PLL | 11.1 | 0.09 | 0.11 | 28.1 | 0.22 | 0.37 | 57.1 | 0 |
| CFOP VHLS->COLL->EPLL | 0.16 | 0.10 | 0.14 | 1.02 | 0.25 | 0.92 | 57.0 | 0 |
| CFOP full CN | 0.07 | 0.08 | 0.10 | 0.20 | 0.17 | 0.23 | 55.6 | 0 |
| Roux | 24.7 | 39.5 | 84.9 | 51.3 | 54.5 | 115 | 42.5 | 58,561 |
| Roux EOLR | 3.83 | 39.8 | 83.5 | 6.64 | 54.2 | 114 | 42.0 | 67,083 |
| Roux full CN | 7.84 | 29.1 | 123 | 9.41 | 41.1 | 177 | 43.8 | 43,175 |
| ZZ EOLine | 0.12 | 0.08 | 0.12 | 1.88 | 0.21 | 0.42 | 58.2 | 0 |
| ZZ EOCross | 0.09 | 0.08 | 0.12 | 0.28 | 0.18 | 0.29 | 55.5 | 0 |
| Petrus | 27.5 | 2.09 | 13.4 | 46.0 | 3.15 | 21.2 | 47.0 | 5,496 |
| BLD M2/OP | 0.09 | 0.03 | 0.09 | 1.08 | 0.06 | 0.15 | 222.1 | 0 |
| BLD Old Pochmann | 0.03 | 0.07 | 0.09 | 0.06 | 0.07 | 0.09 | 359.0 | 0 |
| Optimal Fast HTM | 198 | 2.38 | 8.23 | 255 | 3.38 | 16.5 | 22.9 | 288,076 |

| Preset | CLI median wall | CLI p95 wall | CLI median reported | Avg HTM | Avg nodes |
|---|---:|---:|---:|---:|---:|
| CFOP OLL->PLL | 23.6 | 25.6 | 21.6 | 56.5 | 0 |
| CFOP 2-look LL | 23.9 | 25.3 | 21.8 | 65.2 | 0 |
| CFOP COLL->EPLL | 24.0 | 25.3 | 22.0 | 58.5 | 0 |
| CFOP OLLCP->EPLL | 24.8 | 26.5 | 22.8 | 53.8 | 0 |
| CFOP ZBLS->ZBLL | 25.7 | 27.1 | 23.0 | 49.4 | 0 |
| CFOP WV->PLL | 33.7 | 36.0 | 31.8 | 57.1 | 0 |
| CFOP VHLS->COLL->EPLL | 23.9 | 24.4 | 21.9 | 57.0 | 0 |
| CFOP full CN | 24.0 | 25.9 | 22.2 | 55.6 | 0 |
| Roux | 62.1 | 107 | 60.0 | 42.5 | 58,561 |
| Roux EOLR | 64.4 | 111 | 61.9 | 42.0 | 67,083 |
| Roux full CN | 52.0 | 147 | 50.0 | 43.8 | 43,175 |
| ZZ EOLine | 14.3 | 17.4 | 12.4 | 58.2 | 0 |
| ZZ EOCross | 14.4 | 16.2 | 12.4 | 55.5 | 0 |
| Petrus | 21.1 | 31.5 | 19.1 | 47.0 | 5,496 |
| BLD M2/OP | 1.56 | 1.91 | 0.11 | 222.1 | 0 |
| BLD Old Pochmann | 1.60 | 2.60 | 0.12 | 359.0 | 0 |
| Optimal Fast HTM | 45.3 | 52.1 | 3.61 | 22.9 | 288,076 |

## In-process native vs WASM: proven optimal (short scrambles)

| Preset | Native first | Native median | Native p95 | WASM first | WASM median | WASM p95 | Avg HTM | Avg QTM | Avg nodes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Optimal Proven HTM | 208 | 0.14 | 208 | 264 | 0.22 | 264 | 7.5 | 10.4 | 49,425 |
| Optimal Proven QTM | 1.45 | 1.15 | 221 | 0.35 | 0.79 | 323 | 7.6 | 10.4 | 4,820,355 |

| Preset | CLI median wall | CLI p95 wall | CLI median reported | Avg HTM | Avg QTM | Avg nodes |
|---|---:|---:|---:|---:|---:|---:|
| Optimal Proven HTM | 41.0 | 44.5 | 0.05 | 7.5 | 10.4 | 49,425 |
| Optimal Proven QTM | 41.2 | 268 | 0.78 | 7.6 | 10.4 | 4,820,355 |


## Multi-puzzle Phase 1 — Square-1 (2026-12-19)

- Host/toolchain: same as above; single-threaded WASM build 819 KB (Emscripten).
- Cold process startup/shape-table build: `cube-solver solve --puzzle sq1 ... --json`
  reported ~130–145 ms wall including table build (first Square-1 solve).
- Warm soak (`sq1_tests`, 10,000 distinct states derived from random-state
  targets per method): Vandenbergh 10,000 states in ~789 ms (~0.08 ms/solve,
  max 162 moves); Lin 10,000 states in ~757 ms (~0.08 ms/solve, max 180 moves).
- Full random-state scrambles (native, 300 deterministic seeds): first call
  ~295 ms including one-time table build (~20 MB), average 27 ms (median
  13 ms, p90 70 ms, p99 251 ms); 300/300 parsed (299 non-cubic), 17–31
  tokens (median 24), deterministic repeats matched.
- WASM smoke (`web/scripts/wasm-smoke.mjs`, Node in-module): first Vandenbergh
  solve ~290 ms including shape table build; subsequent Lin solve ~34 ms;
  Square-1 random scramble generation and parsing pass through WASM.
- CLI tests cover JSON/exit codes, stop/single-stage, preconditions and limits;
  Playwright covers selector, 3D view, scramble/random scramble, solve,
  stage breakdown, playback, cleared beta badges and per-puzzle state preservation.
- Adversarial shapes: 121 unique fixtures (120 non-cubic, including cut-jammed
  and single-twist states), solved and replayed by both Vandenbergh and Lin.

## Multi-puzzle Phase 2 — Cube family (2026-12-24)

- Host/toolchain: same as above; single-threaded WASM build 1.1 MB
  (`web/public/wasm/cube_solver.wasm`, 13 KB JS glue).
- Helper: `./build/bench_cube_family --states 200` generates distinct random
  valid states directly with layer moves (no scramble parsing), warms tables
  first, solves and replays each state, and prints warm latency percentiles.
- 2×2 optimal mixes HTM/QTM 100/100; NxN reduction/Yau/beginner cycle sizes
  3/4/5 (67/67/66 states each).

| Preset | Warmup | Avg ms | Median ms | p95 ms | Avg moves | Max moves |
|---|---:|---:|---:|---:|---:|---:|
| 2x2 optimal (HTM/QTM) | 812 ms / 2 | 0.006 | 0.005 | 0.007 | 7.9 | 12 |
| 2x2 ortega | 649 ms / 2 | 0.010 | 0.010 | 0.012 | 17.6 | 23 |
| 2x2 lbl | 678 ms / 2 | 0.010 | 0.010 | 0.013 | 17.1 | 26 |
| 4x4 reduction | 68.4 ms / 2 | 0.589 | 0.555 | 0.856 | 455.9 | 524 |
| 4x4 yau (beta) | 1.81 ms / 2 | 0.553 | 0.532 | 0.775 | 452.3 | 521 |
| nxn reduction (sizes 3/4/5) | 12.2 ms / 6 | 0.592 | 0.536 | 0.976 | 379.3 | 781 |
| nxn yau (beta, sizes 3/4/5) | 3.98 ms / 6 | 0.709 | 0.581 | 1.182 | 377.1 | 741 |
| nxn beginner (sizes 3/4/5) | 3.19 ms / 6 | 0.568 | 0.527 | 0.916 | 386.6 | 777 |


- Deterministic soak (`./build/cube_soak_tests --states 10000`, fixed seed
  `104375236039220`): 80,000 verified distinct states (10,000 per method,
  alternating 2×2 HTM/QTM; NxN sizes 3/4/5), 0 failures, 40.1 s single-threaded
  wall including state generation and replay. Per-state solve+verify timings:
  2×2 optimal 0.006 ms (max 13 moves), Ortega 0.010 ms (23), LBL 0.010 ms (27),
  4×4 reduction 0.547 ms (583), 4×4 Yau 0.565 ms (555), NxN reduction 0.598 ms
  (808), NxN Yau 0.703 ms (768), NxN beginner 0.598 ms (784). The nightly
  workflow runs the same seed with `--states 200000` (estimated ~13 minutes).
