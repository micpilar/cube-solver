# Cube Solver benchmark

- Date: 2026-12-18
- Host: Intel(R) Core(TM) i7-1065G7 CPU @ 1.30GHz, 8 logical cores, Linux 7.3.7-2-cachyos (x86_64)
- Native compiler: g++ (GCC) 16.2.1 20261122
- Emscripten: emcc (Emscripten gcc/clang-like replacement + linker emulating GNU ld) 7.0.5 (8a4769663e53a3b44b1da03809cb079b45e032a4)
- Node: v26.15.0
- Main suite: 20 random 22-move scrambles (`bench/scrambles.txt`) for 16 method presets + Optimal Fast HTM.
- Proven suite: 8 random 8-move scrambles (`bench/scrambles_short.txt`) for Optimal Proven HTM/QTM (short states keep proof search time bounded).

Native runs in-process via `build/bench_native`; WASM runs in-module via `bench/wasm_bench.mjs` with the module loaded once. `first` is the first trial of that method in the process (includes lazy table builds); `median`/`p95` are over all trials. CLI numbers are fresh-process wall times for `cube-solver solve ... --json` and include process startup and per-process lazy tables.

- WASM module load: 10.6 ms; cold Kociemba tables: 4,031,685 states.
- Cold Kociemba table build via CLI (`tables build`): 539 ms reported, 544 ms wall, cache file 4,031,721 bytes.

## In-process native vs WASM: main presets

| Preset | Native first | Native median | Native p95 | WASM first | WASM median | WASM p95 | Avg HTM | Avg nodes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| CFOP OLL->PLL | 59.4 | 0.04 | 0.06 | 121 | 0.14 | 0.28 | 62.5 | 0 |
| CFOP 2-look LL | 2.04 | 0.05 | 0.06 | 7.21 | 0.24 | 0.38 | 71.8 | 0 |
| CFOP COLL->EPLL | 0.95 | 0.04 | 0.07 | 3.71 | 0.22 | 1.15 | 66.1 | 0 |
| CFOP OLLCP->EPLL | 3.62 | 0.04 | 0.05 | 6.66 | 0.13 | 1.09 | 61.0 | 0 |
| CFOP ZBLS->ZBLL | 7.59 | 0.04 | 0.05 | 17.4 | 0.17 | 0.27 | 54.4 | 0 |
| CFOP WV->PLL | 32.1 | 0.04 | 0.06 | 78.7 | 0.11 | 0.15 | 63.5 | 0 |
| CFOP VHLS->COLL->EPLL | 0.25 | 0.05 | 0.06 | 0.46 | 0.12 | 0.30 | 62.8 | 0 |
| CFOP full CN | 0.04 | 0.04 | 0.06 | 0.12 | 0.10 | 0.12 | 60.5 | 0 |
| Roux | 107 | 16.1 | 107 | 192 | 22.9 | 192 | 50.4 | 73,361 |
| Roux EOLR | 47.1 | 16.5 | 103 | 66.9 | 23.9 | 134 | 48.3 | 73,361 |
| Roux full CN | 3.78 | 9.96 | 35.1 | 5.33 | 15.1 | 48.9 | 47.6 | 48,012 |
| ZZ EOLine | 0.07 | 0.04 | 0.06 | 0.11 | 0.10 | 0.17 | 65.8 | 0 |
| ZZ EOCross | 0.04 | 0.04 | 0.04 | 0.08 | 0.09 | 0.11 | 66.5 | 0 |
| Petrus | 48.8 | 1.27 | 13.4 | 76.7 | 2.05 | 16.7 | 51.3 | 7,789 |
| BLD M2/OP | 0.23 | 0.08 | 0.11 | 2.49 | 0.24 | 0.38 | 222.1 | 0 |
| BLD Old Pochmann | 0.10 | 0.11 | 0.12 | 0.25 | 0.23 | 0.31 | 359.0 | 0 |
| Optimal Fast HTM | 563 | 5.72 | 36.8 | 721 | 7.25 | 39.3 | 22.9 | 288,076 |

| Preset | CLI median wall | CLI p95 wall | CLI median reported | Avg HTM | Avg nodes |
|---|---:|---:|---:|---:|---:|
| CFOP OLL->PLL | 64.0 | 67.8 | 59.3 | 62.5 | 0 |
| CFOP 2-look LL | 62.8 | 69.4 | 58.2 | 71.8 | 0 |
| CFOP COLL->EPLL | 63.6 | 66.5 | 58.9 | 66.1 | 0 |
| CFOP OLLCP->EPLL | 65.1 | 69.6 | 60.3 | 61.0 | 0 |
| CFOP ZBLS->ZBLL | 67.3 | 75.4 | 62.5 | 54.4 | 0 |
| CFOP WV->PLL | 39.2 | 43.9 | 34.9 | 63.5 | 0 |
| CFOP VHLS->COLL->EPLL | 64.3 | 71.0 | 60.0 | 62.8 | 0 |
| CFOP full CN | 62.9 | 65.6 | 58.4 | 60.5 | 0 |
| Roux | 76.7 | 160 | 71.4 | 50.4 | 73,361 |
| Roux EOLR | 79.6 | 164 | 74.2 | 48.3 | 73,361 |
| Roux full CN | 68.4 | 95.3 | 63.8 | 47.6 | 48,012 |
| ZZ EOLine | 36.1 | 37.8 | 31.8 | 65.8 | 0 |
| ZZ EOCross | 36.3 | 38.0 | 31.8 | 66.5 | 0 |
| Petrus | 49.9 | 52.8 | 45.6 | 51.3 | 7,789 |
| BLD M2/OP | 4.15 | 4.24 | 0.29 | 222.1 | 0 |
| BLD Old Pochmann | 4.23 | 4.69 | 0.32 | 359.0 | 0 |
| Optimal Fast HTM | 114 | 127 | 5.27 | 22.9 | 288,076 |

## In-process native vs WASM: proven optimal (short scrambles)

| Preset | Native first | Native median | Native p95 | WASM first | WASM median | WASM p95 | Avg HTM | Avg QTM | Avg nodes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Optimal Proven HTM | 545 | 0.22 | 545 | 727 | 0.91 | 727 | 7.5 | 10.4 | 49,425 |
| Optimal Proven QTM | 0.46 | 1.42 | 623 | 0.84 | 2.17 | 909 | 7.6 | 10.4 | 4,820,355 |

| Preset | CLI median wall | CLI p95 wall | CLI median reported | Avg HTM | Avg QTM | Avg nodes |
|---|---:|---:|---:|---:|---:|---:|
| Optimal Proven HTM | 106 | 123 | 0.11 | 7.5 | 10.4 | 49,425 |
| Optimal Proven QTM | 107 | 676 | 1.54 | 7.6 | 10.4 | 4,820,355 |

