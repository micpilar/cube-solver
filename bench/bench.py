#!/usr/bin/env python3
"""Run native, WASM and CLI benchmarks and emit a markdown report.

Two deterministic suites are used:
  - main:   16 method presets + Optimal Fast HTM on 20 random 22-move scrambles
            (`bench/scrambles.txt`).
  - proven: Optimal Proven HTM and Optimal Proven QTM on 8 random 8-move
            scrambles (`bench/scrambles_short.txt`). Full 22-move optimal
            proofs can take many seconds each; short states keep the total
            benchmark bounded while still exercising the proven search.

Native in-process timings come from `build/bench_native` (first trial includes
lazy table builds; later trials are warm). WASM timings come from
`bench/wasm_bench.mjs` (module loaded once, 400k-node slices like the web
worker). The CLI column measures whole-process wall time for `cube-solver
solve ... --json` and includes process startup and per-process lazy tables.

Usage:
  python3 bench/bench.py [--trials N] [--proven-trials M] [--skip-cli]
                         [--output bench/RESULTS.md]
"""
from __future__ import annotations

import argparse
import json
import os
import platform
import random
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SCRAMBLE_FILE = ROOT / "bench" / "scrambles.txt"
SCRAMBLE_SHORT_FILE = ROOT / "bench" / "scrambles_short.txt"
CLI = ROOT / "build" / "cube-solver"
BENCH_NATIVE = ROOT / "build" / "bench_native"
WASM_BENCH = ROOT / "bench" / "wasm_bench.mjs"

FACES = ["U", "R", "F", "D", "L", "B"]
SUFFIX = ["", "2", "'"]
MAIN_TRIALS = 20
MAIN_LENGTH = 22
MAIN_SEED = 20261217
PROVEN_TRIALS = 8
PROVEN_LENGTH = 8
PROVEN_SEED = 20261219

# (name, CLI args, WASM config, suite); same order/names as bench_native.cpp
# and bench/wasm_bench.mjs.
PRESETS = [
    ("CFOP OLL->PLL", ["--method", "cfop"], "method=cfop", "main"),
    ("CFOP 2-look LL", ["--method", "cfop", "--oll-looks", "2", "--pll-looks", "2"],
     "method=cfop&ollLooks=2&pllLooks=2", "main"),
    ("CFOP COLL->EPLL", ["--method", "cfop", "--ll-plan", "coll_epll"],
     "method=cfop&llPlan=coll_epll", "main"),
    ("CFOP OLLCP->EPLL", ["--method", "cfop", "--ll-plan", "ollcp_epll"],
     "method=cfop&llPlan=ollcp_epll", "main"),
    ("CFOP ZBLS->ZBLL", ["--method", "cfop", "--ll-plan", "zbls_zbll"],
     "method=cfop&llPlan=zbls_zbll", "main"),
    ("CFOP WV->PLL", ["--method", "cfop", "--ll-plan", "wv"],
     "method=cfop&llPlan=wv", "main"),
    ("CFOP VHLS->COLL->EPLL", ["--method", "cfop", "--ll-plan", "vhls"],
     "method=cfop&llPlan=vhls", "main"),
    ("CFOP full CN", ["--method", "cfop", "--neutrality", "full"],
     "method=cfop&neutrality=full", "main"),
    ("Roux", ["--method", "roux"], "method=roux", "main"),
    ("Roux EOLR", ["--method", "roux", "--roux-eolr"], "method=roux&rouxEolr=1", "main"),
    ("Roux full CN", ["--method", "roux", "--neutrality", "full"],
     "method=roux&neutrality=full", "main"),
    ("ZZ EOLine", ["--method", "zz"], "method=zz", "main"),
    ("ZZ EOCross", ["--method", "zz", "--zz-cross"], "method=zz&zzCross=1", "main"),
    ("Petrus", ["--method", "petrus"], "method=petrus", "main"),
    ("BLD M2/OP", ["--method", "bld"], "method=bld", "main"),
    ("BLD Old Pochmann", ["--method", "bld", "--bld-edges", "op"],
     "method=bld&bldM2Edges=0", "main"),
    ("Optimal Fast HTM", ["--method", "optimal", "--optimal-mode", "fast", "--metric", "htm"],
     "method=optimal&optimalMode=fast&metric=htm", "main"),
    ("Optimal Proven HTM", ["--method", "optimal", "--optimal-mode", "optimal", "--metric", "htm"],
     "method=optimal&optimalMode=optimal&metric=htm", "proven"),
    ("Optimal Proven QTM", ["--method", "optimal", "--optimal-mode", "optimal", "--metric", "qtm"],
     "method=optimal&optimalMode=optimal&metric=qtm", "proven"),
]


def make_scrambles(n: int, length: int, seed: int) -> list[str]:
    rng = random.Random(seed)
    out = []
    for _ in range(n):
        moves = []
        last = None
        for _ in range(length):
            face = rng.choice([f for f in FACES if f != last])
            last = face
            moves.append(face + rng.choice(SUFFIX))
        out.append(" ".join(moves))
    return out


def load_scrambles(path: Path, n: int, length: int, seed: int) -> list[str]:
    if not path.exists():
        path.write_text("\n".join(make_scrambles(n, length, seed)) + "\n")
    scrambles = [
        line.strip()
        for line in path.read_text().splitlines()
        if line.strip() and not line.lstrip().startswith("#")
    ]
    if len(scrambles) != n:
        scrambles = make_scrambles(n, length, seed)
        path.write_text("\n".join(scrambles) + "\n")
    return scrambles


def run_json(cmd: list[str], timeout: float = 120.0) -> tuple[dict, float]:
    t0 = time.perf_counter()
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired as exc:
        raise RuntimeError(f"command timed out after {timeout:.0f}s: {' '.join(cmd)}") from exc
    wall = (time.perf_counter() - t0) * 1000.0
    if proc.returncode != 0:
        raise RuntimeError(
            f"command failed ({proc.returncode}): {' '.join(cmd)}\n{proc.stderr[:500]}"
        )
    if not proc.stdout.strip():
        raise RuntimeError(f"command produced no JSON: {' '.join(cmd)}\n{proc.stderr[:500]}")
    return json.loads(proc.stdout), wall


def cli_suite(presets: list[tuple], scrambles: list[str], cache: Path) -> list[dict]:
    results = []
    for name, args, _config, _suite in presets:
        walls = []
        reported = []
        htm = []
        qtm = []
        nodes = []
        for scramble in scrambles:
            d, wall = run_json(
                [str(CLI), "solve", scramble, "--json", "--progress", "none",
                 "--cache-dir", str(cache), *args]
            )
            if not (d.get("ok") and d.get("verified")):
                raise RuntimeError(f"CLI solve failed for {name}: {d.get('error')}")
            walls.append(wall)
            reported.append(d["elapsedMs"])
            htm.append(d["htm"])
            qtm.append(d["qtm"])
            nodes.append(d["nodes"])
        walls.sort()
        reported.sort()
        results.append({
            "name": name,
            "timed": len(walls),
            "medianWallMs": round(statistics.median(walls), 2),
            "p95WallMs": round(percentile(walls, 0.95), 2),
            "medianReportedMs": round(statistics.median(reported), 2),
            "avgHtm": round(sum(htm) / len(htm), 1),
            "avgQtm": round(sum(qtm) / len(qtm), 1),
            "avgNodes": round(sum(nodes) / len(nodes), 0),
        })
    return results


def percentile(sorted_values: list[float], p: float) -> float:
    if not sorted_values:
        return 0.0
    idx = max(0, min(len(sorted_values) - 1, int(len(sorted_values) * p + 0.999999) - 1))
    return sorted_values[idx]


def fmt(x, digits: int = 2) -> str:
    if isinstance(x, float):
        if abs(x) >= 100:
            return f"{x:,.0f}"
        if abs(x) >= 10:
            return f"{x:.1f}"
        return f"{x:.{digits}f}"
    return str(x)


def command_version(cmd: list[str]) -> str | None:
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.TimeoutExpired):
        return None
    text = (proc.stdout or proc.stderr).strip().splitlines()
    return text[0].strip() if text else None


def emcc_version() -> str | None:
    candidates = [
        shutil.which("em++"),
        shutil.which("emcc"),
        str(Path.home() / "emsdk" / "upstream" / "emscripten" / "em++"),
    ]
    for cand in candidates:
        if not cand:
            continue
        version = command_version([cand, "--version"])
        if version:
            return version
    return None


def cpu_model() -> str:
    try:
        for line in Path("/proc/cpuinfo").read_text().splitlines():
            if line.startswith("model name"):
                return line.split(":", 1)[1].strip()
    except OSError:
        pass
    return platform.processor() or platform.machine()


def run_json_bench(cmd: list[str], timeout: float = 300.0) -> dict:
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, check=True, timeout=timeout)
    except subprocess.TimeoutExpired as exc:
        raise RuntimeError(f"benchmark timed out after {timeout:.0f}s: {' '.join(cmd)}") from exc
    return json.loads(proc.stdout)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--trials", type=int, default=MAIN_TRIALS,
                    help="number of main 22-move scrambles")
    ap.add_argument("--proven-trials", type=int, default=PROVEN_TRIALS,
                    help="number of short 8-move scrambles for proven optimal")
    ap.add_argument("--skip-cli", action="store_true")
    ap.add_argument("--output", type=Path, default=None,
                    help="write the markdown report to this path as well")
    args = ap.parse_args()

    main_scrambles = load_scrambles(SCRAMBLE_FILE, args.trials, MAIN_LENGTH, MAIN_SEED)
    proven_scrambles = load_scrambles(
        SCRAMBLE_SHORT_FILE, args.proven_trials, PROVEN_LENGTH, PROVEN_SEED
    )
    main_presets = [p for p in PRESETS if p[3] == "main"]
    proven_presets = [p for p in PRESETS if p[3] == "proven"]

    native_main = run_json_bench(
        [str(BENCH_NATIVE), str(SCRAMBLE_FILE), "main"]
    )
    native_proven = run_json_bench(
        [str(BENCH_NATIVE), str(SCRAMBLE_SHORT_FILE), "proven"]
    )
    wasm_main = run_json_bench(
        ["node", str(WASM_BENCH), str(SCRAMBLE_FILE), "main"]
    )
    wasm_proven = run_json_bench(
        ["node", str(WASM_BENCH), str(SCRAMBLE_SHORT_FILE), "proven"]
    )

    cli_main, cli_proven, cold_build = [], [], {}
    if not args.skip_cli:
        with tempfile.TemporaryDirectory() as tmp:
            cache = Path(tmp) / "cache"
            built, build_wall = run_json(
                [str(CLI), "tables", "build", "--cache-dir", str(cache), "--json"]
            )
            cold_build = {
                "wallMs": round(build_wall, 1),
                "reportedMs": built.get("elapsedMs", 0),
                "bytes": built.get("bytes", 0),
            }
            cli_main = cli_suite(main_presets, main_scrambles, cache)
            cli_proven = cli_suite(proven_presets, proven_scrambles, cache)

    node_version = subprocess.run(
        ["node", "--version"], capture_output=True, text=True
    ).stdout.strip()
    gxx_version = command_version(["g++", "--version"])
    emcc = emcc_version()

    lines: list[str] = []
    add = lines.append
    add("# Cube Solver benchmark")
    add("")
    add(f"- Date: {time.strftime('%Y-%m-%d')}")
    add(f"- Host: {cpu_model()}, {os.cpu_count()} logical cores, "
        f"{platform.system()} {platform.release()} ({platform.machine()})")
    if gxx_version:
        add(f"- Native compiler: {gxx_version}")
    if emcc:
        add(f"- Emscripten: {emcc}")
    add(f"- Node: {node_version}")
    add(f"- Main suite: {len(main_scrambles)} random {MAIN_LENGTH}-move scrambles "
        "(`bench/scrambles.txt`) for 16 method presets + Optimal Fast HTM.")
    add(f"- Proven suite: {len(proven_scrambles)} random {PROVEN_LENGTH}-move scrambles "
        "(`bench/scrambles_short.txt`) for Optimal Proven HTM/QTM "
        "(short states keep proof search time bounded).")
    add("- Multi-solution search: default Normal depth (up to 4 early-stage candidates) "
        "for CFOP, Roux, ZZ and Petrus.")
    add("")
    add("Native runs in-process via `build/bench_native`; WASM runs in-module via "
        "`bench/wasm_bench.mjs` with the module loaded once. `first` is the first "
        "trial of that method in the process (includes lazy table builds); "
        "`median`/`p95` are over all trials. CLI numbers are fresh-process wall "
        "times for `cube-solver solve ... --json` and include process startup and "
        "per-process lazy tables.")
    add("")
    add(f"- WASM module load: {wasm_main['loadMs']:.1f} ms; "
        f"cold Kociemba tables: {wasm_main['kociembaTableStates']:,} states.")
    if cold_build:
        add(f"- Cold Kociemba table build via CLI (`tables build`): "
            f"{cold_build['reportedMs']:.0f} ms reported, {cold_build['wallMs']:.0f} ms wall, "
            f"cache file {cold_build['bytes']:,} bytes.")
    add("")

    def table_suite(title: str, presets: list[tuple], native: dict, wasm: dict,
                    cli: list[dict], trials: int, show_qtm: bool) -> None:
        add(f"## {title}\n")
        native_map = {p["name"]: p for p in native["presets"]}
        wasm_map = {p["name"]: p for p in wasm["presets"]}
        cli_map = {p["name"]: p for p in cli}
        expected = [p[0] for p in presets]
        assert set(native_map) == set(expected), (set(native_map), set(expected))
        assert set(wasm_map) == set(expected), (set(wasm_map), set(expected))
        if cli_map:
            assert set(cli_map) == set(expected), (set(cli_map), set(expected))

        add("| Preset | Native first | Native median | Native p95 | WASM first | "
            "WASM median | WASM p95 | Avg HTM |" + (" Avg QTM |" if show_qtm else "") +
            " Avg nodes |")
        add("|---|---:|---:|---:|---:|---:|---:|---:|" + ("---:|" if show_qtm else "") + "---:|")
        for name, _args, _config, _suite in presets:
            pn = native_map[name]
            pw = wasm_map[name]
            assert pn["timed"] == trials and pw["timed"] == trials, (name, pn, pw)
            assert pn["failures"] == 0 and pw["failures"] == 0, (name, pn, pw)
            row = (
                f"| {name} | {fmt(pn['firstMs'])} | {fmt(pn['medianMs'])} | "
                f"{fmt(pn['p95Ms'])} | {fmt(pw['firstMs'])} | {fmt(pw['medianMs'])} | "
                f"{fmt(pw['p95Ms'])} | {pn['avgHtm']:.1f} |"
            )
            if show_qtm:
                row += f" {pn['avgQtm']:.1f} |"
            row += f" {pn['avgNodes']:,.0f} |"
            add(row)
        add("")

        if cli:
            add("| Preset | CLI median wall | CLI p95 wall | CLI median reported | "
                "Avg HTM |" + (" Avg QTM |" if show_qtm else "") + " Avg nodes |")
            add("|---|---:|---:|---:|---:|" + ("---:|" if show_qtm else "") + "---:|")
            for name, _args, _config, _suite in presets:
                pc = cli_map[name]
                assert pc["timed"] == trials, (name, pc)
                row = (
                    f"| {name} | {fmt(pc['medianWallMs'])} | {fmt(pc['p95WallMs'])} | "
                    f"{fmt(pc['medianReportedMs'])} | {pc['avgHtm']:.1f} |"
                )
                if show_qtm:
                    row += f" {pc['avgQtm']:.1f} |"
                row += f" {pc['avgNodes']:,.0f} |"
                add(row)
            add("")

    table_suite("In-process native vs WASM: main presets", main_presets,
                native_main, wasm_main, cli_main, len(main_scrambles), False)
    table_suite("In-process native vs WASM: proven optimal (short scrambles)", proven_presets,
                native_proven, wasm_proven, cli_proven, len(proven_scrambles), True)

    report = "\n".join(lines) + "\n"
    if args.output:
        args.output.write_text(report)
        print(f"Wrote {args.output}")
    else:
        sys.stdout.write(report)
    return 0


if __name__ == "__main__":
    sys.exit(main())
