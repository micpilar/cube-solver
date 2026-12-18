#!/usr/bin/env node
// In-module WASM benchmark (mirrors bench/bench_native.cpp).
// Usage: node bench/wasm_bench.mjs <scrambles.txt> [main|proven|all]
// The module is loaded once; each preset's first trial includes any lazy table
// build for that method, later trials are warm (as in the web worker).
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import createCubeModule from '../web/public/wasm/cube_solver.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const wasmDir = path.resolve(here, '../web/public/wasm');
const scrambleFile = process.argv[2] ?? path.join(here, 'scrambles.txt');
const suiteArg = process.argv[3] ?? 'all';
if (!['all', 'main', 'proven'].includes(suiteArg)) {
  console.error(`wasm_bench: unknown suite '${suiteArg}'`);
  process.exit(1);
}
const fs = await import('node:fs');
const scrambles = fs
  .readFileSync(scrambleFile, 'utf8')
  .split(/\r?\n/)
  .map((l) => l.trim())
  .filter((l) => l && !l.startsWith('#'));

const tLoad0 = performance.now();
const mod = await createCubeModule({ locateFile: (file) => path.join(wasmDir, file) });
const loadMs = performance.now() - tLoad0;

function allocString(s) {
  const len = mod.lengthBytesUTF8(s) + 1;
  const ptr = mod._malloc(len);
  mod.stringToUTF8(s, ptr, len);
  return ptr;
}
function withStrings(strings, fn) {
  const ptrs = strings.map(allocString);
  try {
    return fn(...ptrs);
  } finally {
    for (const p of ptrs) mod._free(p);
  }
}
function json(ptr) {
  return JSON.parse(mod.UTF8ToString(ptr));
}
const outBuf = mod._malloc(128);
const errBuf = mod._malloc(1024);
function parseScramble(text) {
  return withStrings([text], (p) => {
    const ok = mod._cs_parse_scramble(p, outBuf, 128, errBuf, 1024);
    if (!ok) throw new Error(mod.UTF8ToString(errBuf));
    return mod.UTF8ToString(outBuf);
  });
}
const facelets = scrambles.map(parseScramble);

const PRESETS = [
  ['CFOP OLL->PLL', 'main', 'method=cfop'],
  ['CFOP 2-look LL', 'main', 'method=cfop&ollLooks=2&pllLooks=2'],
  ['CFOP COLL->EPLL', 'main', 'method=cfop&llPlan=coll_epll'],
  ['CFOP OLLCP->EPLL', 'main', 'method=cfop&llPlan=ollcp_epll'],
  ['CFOP ZBLS->ZBLL', 'main', 'method=cfop&llPlan=zbls_zbll'],
  ['CFOP WV->PLL', 'main', 'method=cfop&llPlan=wv'],
  ['CFOP VHLS->COLL->EPLL', 'main', 'method=cfop&llPlan=vhls'],
  ['CFOP full CN', 'main', 'method=cfop&neutrality=full'],
  ['Roux', 'main', 'method=roux'],
  ['Roux EOLR', 'main', 'method=roux&rouxEolr=1'],
  ['Roux full CN', 'main', 'method=roux&neutrality=full'],
  ['ZZ EOLine', 'main', 'method=zz'],
  ['ZZ EOCross', 'main', 'method=zz&zzCross=1'],
  ['Petrus', 'main', 'method=petrus'],
  ['BLD M2/OP', 'main', 'method=bld'],
  ['BLD Old Pochmann', 'main', 'method=bld&bldM2Edges=0'],
  ['Optimal Fast HTM', 'main', 'method=optimal&optimalMode=fast&metric=htm'],
  ['Optimal Proven HTM', 'proven', 'method=optimal&optimalMode=optimal&metric=htm'],
  ['Optimal Proven QTM', 'proven', 'method=optimal&optimalMode=optimal&metric=qtm'],
];

function percentile(sorted, p) {
  if (!sorted.length) return 0;
  let idx = Math.ceil(p * sorted.length) - 1;
  if (idx < 0) idx = 0;
  if (idx >= sorted.length) idx = sorted.length - 1;
  return sorted[idx];
}
function median(sorted) {
  if (!sorted.length) return 0;
  const n = sorted.length;
  return n % 2 ? sorted[n / 2] : 0.5 * (sorted[n / 2 - 1] + sorted[n / 2]);
}

let tableTotal = 0;
const presets = [];
for (const [name, suite, config] of PRESETS) {
  if (suiteArg !== 'all' && suite !== suiteArg) continue;
  const walls = [];
  const reported = [];
  let firstMs = -1;
  let htmSum = 0;
  let qtmSum = 0;
  let nodeSum = 0;
  let failures = 0;
  for (let i = 0; i < facelets.length; ++i) {
    const handle = withStrings([facelets[i], config], (pf, pc) => mod._cs_start(pf, pc));
    if (!handle) {
      failures++;
      continue;
    }
    const t0 = performance.now();
    let status = 0;
    let steps = 0;
    try {
      while (status === 0 && steps < 100000) {
        status = mod._cs_step(handle, 400000);
        steps++;
        if (config.startsWith('method=optimal') && i === 0) {
          const prog = json(mod._cs_progress_json(handle));
          if (prog.tableTotal > tableTotal) tableTotal = prog.tableTotal;
        }
      }
      const wall = performance.now() - t0;
      const res = json(mod._cs_result_json(handle));
      if (status !== 1 || !res.ok || !res.verified) {
        failures++;
        continue;
      }
      if (i === 0) firstMs = wall;
      walls.push(wall);
      reported.push(res.elapsedMs);
      htmSum += res.htm;
      qtmSum += res.qtm;
      nodeSum += res.nodes;
    } finally {
      mod._cs_free(handle);
    }
  }
  walls.sort((a, b) => a - b);
  reported.sort((a, b) => a - b);
  const n = walls.length;
  presets.push({
    name,
    timed: n,
    failures,
    firstMs: Number(firstMs.toFixed(3)),
    medianMs: Number(median(walls).toFixed(3)),
    p95Ms: Number(percentile(walls, 0.95).toFixed(3)),
    reportedMedianMs: Number(median(reported).toFixed(3)),
    avgHtm: n ? Number((htmSum / n).toFixed(1)) : 0,
    avgQtm: n ? Number((qtmSum / n).toFixed(1)) : 0,
    avgNodes: n ? Math.round(nodeSum / n) : 0,
  });
}

console.log(
  JSON.stringify(
    { loadMs: Number(loadMs.toFixed(1)), kociembaTableStates: tableTotal, trials: facelets.length, presets },
    null,
    2,
  ),
);
