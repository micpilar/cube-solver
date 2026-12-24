# Multi-Puzzle Development Plan

This document is the source of truth for extending the 3×3×3 solver into a
multi-puzzle WCA-style solver. It complements `PLAN.md` (which records the
completed 3×3×3 work). Steps are ordered and only checked off after their tests
pass. Delivery is incremental: Phase 0 (shared foundation) and Phase 1
(Square-1) are the first milestone.

## Fixed decisions

- Same deliverables: C++20 native CLI/library and static GitHub Pages web app.
- Same web engine: the C++ core compiled to single-threaded WebAssembly and run
  in a Web Worker on plain GitHub Pages (no COOP/COEP headers).
- No native GUI, timer or scramble-generator product is required.
- Existing 3×3×3 methods, notation, white-bottom default, neutrality labels,
  multi-solution search, optimal modes/metrics, last-layer plans and BLD remain
  unchanged and fully regression-tested.
- Every puzzle gets an interactive 3D view (including Clock) and a canonical
  state serialization plus a notation parser/formatter.
- Truly arbitrary NxN: sizes are never rejected solely because they exceed a
  fixed cap. The `nxn` registry entry accepts `--size N` / `size=N` for any
  `N ≥ 2` (with the existing 2×2/3×3/4×4/5×5+ aliases routed to their dedicated
  descriptors where present).
- Advanced methods flagged `beta` stay visibly labelled in the CLI, the WASM
  method registry and the web UI until they pass full soak coverage (see
  below).

## Architecture

1. **PuzzleRegistry and MethodRegistry** (`include/cube/puzzle.hpp`,
   `src/core/puzzle_registry.cpp`).
   - `PuzzleDescriptor` carries: slug, aliases, display name, notation,
     canonical state format, supported input modes, 3D renderer metadata,
     implementation status and method list.
   - `MethodDescriptor` carries: id, name, description, ordered stages,
     stop-after/single-stage choices, supported options, `beta` flag and
     implementation flag.
   - The registry JSON (`cs_puzzles_json`) is shared by the CLI (`puzzles
     --json`), WASM and the web UI so beta badges and unavailable entries are
     never hand-maintained in two places.
2. **Generic session/progress interfaces** (`include/cube/puzzle.hpp`,
   `include/cube/puzzle_session.hpp`, `src/solvers/puzzle_session.cpp`).
   - `PuzzleSession` exposes `start`, resumable `step(workBudget)`, `cancel`,
     `progress`, `result`, `plan`, `error`.
   - `PuzzleSolveResult` has puzzle-agnostic fields plus per-stage token lists.
   - The existing 3×3 `SolveSession` is wrapped by a `Cube3Adapter`; solver
     engines are not rewritten. The legacy 3×3 JSON schema stays byte-for-byte
     compatible.
   - Square-1 (and later puzzles) implement the same interface directly.
3. **CLI and WASM dispatch**.
   - `--puzzle NAME` (default `3x3`) selects the puzzle; existing invocations
     remain valid.
   - `solve --puzzle sq1 "(1,0)/(-1,-1)/(0,1)"` or `--state <canonical>` solves
     Square-1; `validate` checks Square-1 state validity.
   - `puzzles` prints the registry; `puzzles --json` emits the full matrix.
   - WASM adds `cs_puzzles_json`, `cs_parse_puzzle_scramble`,
     `cs_random_scramble` and accepts `puzzle=` in the config string. Existing
     `cs_*` functions keep 3×3 semantics unless `puzzle=` says otherwise.
4. **Web**.
   - Shared puzzle selector driven by the registry; unavailable puzzles are
     shown disabled with their planned methods and status.
   - `PuzzleView` abstraction with `Cube3D` and `Square1View` implementations;
     every puzzle gets orbit controls, state input/display and move playback.
   - Beta method tabs carry a visible `BETA` badge when the registry flags a
     method beta. Square-1 offers Vandenbergh and Lin; both are implemented
     and graduated out of beta.

## Method matrix

| Puzzle | Methods |
| --- | --- |
| 3×3×3 | Optimal, CFOP, Roux, ZZ, Petrus, BLD |
| 2×2×2 | Optimal, Ortega, Layer-by-layer |
| 4×4×4 | Reduction, Yau (beta) |
| NxN (arbitrary N) | Reduction, Yau (beta), Beginner reduction |
| Square-1 | Vandenbergh, Lin |
| Skewb | Optimal, Sarah's Advanced (beta), Layer-by-layer |
| Clock | Standard/Flip, 7-Simul No-Flip (beta) |
| Megaminx | Beginner layer-by-layer, Westlund S2L + 4LLL (beta) |
| Pyraminx | Optimal, Layer-by-layer, V-first/1-Flip (beta) |
| FTO | Beginner, Bencisco (beta) |

Initial beta set (fixed by design): 4×4 Yau, NxN Yau, Square-1 Lin, Skewb
Sarah's Advanced, Clock 7-Simul No-Flip, Megaminx Westlund S2L + 4LLL,
Pyraminx V-first/1-Flip, FTO Bencisco. Square-1 Lin graduated out of beta on
2026-12-19 after passing full coverage (deterministic 10,000-state CI soak plus
200,000-state nightly soak per method, adversarial shapes, notation round-trip,
invalid-state rejection, stage preconditions, CLI JSON/exit codes, WASM smoke
and Playwright). Phase 2 graduated all 2×2×2 methods (Optimal, Ortega, LBL),
4×4×4 Reduction, and NxN Reduction/Beginner after the same coverage; per the
Phase 2 acceptance decision only the two Yau methods (`4x4.yau`, `nxn.yau`)
remain beta (they carry the same soak coverage but stay flagged for now). Among
implemented methods the only beta flags are therefore 4×4 Yau and NxN Yau.

Beta policy: a method is flagged `beta` in the descriptor until it passes the
full soak target (at least 10,000 random valid states per method with diverse
scramble lengths, including adversarial/hard shapes, deterministic seeds in
CI and a longer nightly soak), plus notation round-trip, invalid-state
rejection, stage preconditions, CLI JSON/exit codes, WASM smoke and Playwright
coverage. Beta does not mean unusable; it means the guarantee is not yet full.
The CLI, WASM/registry JSON and web UI all read the flag from the single
registry, so promotions require changing only the descriptor and its tests.

## Incremental phases

### Phase 0 — Shared foundation  ✔ complete
- [x] Add `MULTI_PUZZLE_PLAN.md` and reference it from `PLAN.md`/`README.md`.
- [x] PuzzleRegistry + MethodRegistry with the full matrix, aliases and beta
      flags; JSON export (`puzzles --json`, `cs_puzzles_json`, worker ready).
- [x] Generic PuzzleSession/PuzzleSolveResult interfaces and 3×3 adapter
      (`Cube3Adapter`, preserving the existing solver and legacy JSON).
- [x] CLI: `--puzzle`, `--state`, `puzzles` command; default 3×3 unchanged.
- [x] WASM: registry, puzzle-aware parse/start/plan, exports; existing calls
      remain compatible.
- [x] Web: registry-driven puzzle selector and `PuzzleView` abstraction.
- [x] Tests: registry contents/beta flags/arbitrary NxN acceptance, 3×3 adapter
      parity, CLI `puzzles` JSON and unknown-puzzle errors.

### Phase 1 — Square-1  ✔ complete (no beta methods)
- [x] Engine (`src/sq1/`): 24-slot two-layer state + slice bit, WCA `(x,y)/`
      parser/formatter, slash legality, canonical 25-character state string,
      validation (piece counts and contiguous 1/2-slot pieces per layer ring),
      inverse/repeat helpers.
- [x] Shape abstraction and cubeshape BFS over shape states (top/bottom piece
      start masks + slice bit; target cubic shape with slice solved).
- [x] Vandenbergh solver: Cubeshape → Corner Orientation → Edge Orientation →
      Corner Permutation → Edge Permutation using compact verified macro
      generators; resumable session, live progress and stage stop/single-stage
      preconditions.
- [x] Lin solver: Cubeshape → OBL (Orient Both Layers) → PBL (Permute
      Both Layers); graduated out of beta after full coverage.
- [x] CLI/WASM integration: scramble and canonical-state input, plan preview,
      stage reports, metrics/token lists, exit codes, random scramble export.
- [x] Interactive 3D Square-1 view with orbit, state colouring and move
      playback (twists and slashes); full random-state scramble generation.
- [x] Tests: move algebra/inverse/repeat; exhaustive valid-state checks on sampled
      short states; random-state soak (10,000 states per method in CI, 200,000
      in the nightly workflow); deterministic adversarial/jammed shapes;
      cubeshape reachability; every-stage precondition; macro table coverage;
      CLI JSON/exit/error tests; WASM smoke; Playwright solve + playback +
      no-beta state + switching; benchmarks and timings recorded in
      `bench/RESULTS.md`.
- [x] Docs: README method/notation/state sections, third-party notes,
      `MULTI_PUZZLE_PLAN.md` status.

### Phase 2 — Cube family (2×2, 4×4, arbitrary NxN)  ✔ complete (4×4 Yau / NxN Yau remain beta)
- [x] NxN engine parameterised by size (facelet/cubie state, wide/slice moves,
      centres/wings/triples coordinates, no hard-coded max size). Canonical
      `6*N*N` URFDLB facelets, WCA layer notation (`Rw`, `3Rw`, `2R`,
      `2-3Lw`, lowercase wide aliases, `x/y/z` rotations), validation of size
      only against arithmetic limits, and 2×2/3×3 coefficient compatibility.
- [x] 2×2: Optimal face-turn metric table (HTM/QTM, fast/proven mode), Ortega
      (`face` → `oll` → `pbl`), layer-by-layer (`first_layer` → `oll` →
      `pll`); 3D view. All three methods are non-beta.
- [x] 4×4: Reduction (centres → edge pairing → 3×3, with parity/metric/optimal
      mode options), Yau beta (five stages, parity option); 3D view.
- [x] NxN: Reduction, Yau beta, Beginner reduction; CLI `--size N` /
      `--size=N` plus numeric aliases (tested at N=2,3,4,5,6,7,10,11+ for
      validation/engine/model, solve/CLI at 2,4,5,6, yau/beginner/parity
      variants), web size input (2–1000 3D view) with dynamic state buffers;
      3D view.
- [x] Acceptance: move-engine perft/round-trip tests per size, random-state
      solve verification, stage goals and preconditions, CLI/WASM/Playwright
      coverage, deterministic 10,000-state CI soak and 200,000-state nightly
      soak per method, benchmarks recorded in `bench/RESULTS.md`, docs updated.
      Beta policy: only 4×4 Yau and NxN Yau remain beta; every other cube-family
      method is non-beta with full coverage.

### Phase 3 — Small non-cubes (Skewb, Clock, Pyraminx)
- [ ] Skewb: corner/centre state, Optimal (God's algorithm table), Sarah's
      Advanced beta, layer-by-layer; 3D view.
- [ ] Clock: 14-dial state, Standard/Flip, 7-Simul No-Flip beta, pin-aware
      notation, full 3D view with pins and dials and playback.
- [ ] Pyraminx: tips/centres/edges, Optimal table, layer-by-layer, V-first/1-Flip
      beta; 3D view.
- [ ] Acceptance as above per puzzle, including Clock 3D interaction checks.

### Phase 4 — Megaminx and FTO
- [ ] Megaminx: dodecahedral state/notation, Beginner layer-by-layer, Westlund
      S2L + 4LLL beta; 3D dodecahedron view.
- [ ] FTO: face-turn octahedral state, Beginner, Bencisco beta; 3D octahedron
      view.
- [ ] Acceptance as above with long soak and performance budgets for WASM.

## Cross-phase acceptance

For every puzzle and method:
1. Move-engine unit tests, inverse/repeat algebra, parser/formatter round trips.
2. Random valid state generation (moves from solved) and solver verification by
   replaying the returned solution plus per-stage goal checks.
3. Invalid input rejection with clear errors and stable exit codes (existing
   mapping: 0 success, 2 usage/config, 3 invalid state, 4 solve failure/limit).
4. CLI human + JSON/JSONL schemas for results, plans, progress and registry.
5. WASM smoke: parse, plan, start, sliced step, cancel, result JSON.
6. Playwright: puzzle selection, state input, solve, stage list, 3D playback,
   beta badge visibility.
7. Benchmarks recorded (table build time, solve latency, WASM size).
8. Full 3×3 regression (CTest, soak, CLI script, WASM smoke, Playwright).
9. Docs updated; licence audit for any third-party data (analyses/algorithms
   derived and verified in-repo are preferred; no GPL code/data).

## Risks and mitigations

- **WASM size/time**: share compact lookup tables and generate search tables
  lazily in resumable slices; keep tables in generated C++ where worthwhile.
- **Notation ambiguity**: document exact conventions per puzzle (Square-1
  positive rotations follow the engine's slot-ring direction) and test against
  WCA-style examples.
- **Unbounded NxN**: allocate proportional to requested size, validate resource
  limits explicitly, and avoid compile-time maximums.
- **Beta honesty**: single registry is the only source of beta/available flags
  for CLI and web.
- **3×3 regressions**: keep legacy code path and JSON for 3×3 intact; adapter
  parity tests compare legacy and generic session outputs.
