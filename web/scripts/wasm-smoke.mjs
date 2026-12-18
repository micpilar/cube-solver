#!/usr/bin/env node
// Node smoke test for the shared C++ core compiled to WebAssembly.
// Runs entirely headlessly against web/public/wasm/cube_solver.js and checks
// parsing, plan previews, solving for every method, subset routes, single
// stages, stop-after, optimal modes/metrics, BLD and cancellation.
import assert from 'node:assert/strict';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import createCubeModule from '../public/wasm/cube_solver.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const wasmDir = path.resolve(here, '../public/wasm');
const mod = await createCubeModule({
  locateFile: (file) => path.join(wasmDir, file),
});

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
    return { ok: Boolean(ok), value: ok ? mod.UTF8ToString(outBuf) : mod.UTF8ToString(errBuf) };
  });
}

function parseFacelets(text) {
  return withStrings([text], (p) => {
    const ok = mod._cs_parse_facelets(p, outBuf, 128, errBuf, 1024);
    return { ok: Boolean(ok), value: ok ? mod.UTF8ToString(outBuf) : mod.UTF8ToString(errBuf) };
  });
}

function plan(config) {
  return withStrings([config], (p) => json(mod._cs_plan_json(p)));
}

function solve(facelets, config, budget = 2_000_000, onProgress = null) {
  const handle = withStrings([facelets, config], (pf, pc) => mod._cs_start(pf, pc));
  if (!handle) {
    throw new Error(`cs_start failed for ${config}: ${mod.UTF8ToString(mod._cs_last_error())}`);
  }
  try {
    let status = 0;
    let steps = 0;
    let last = null;
    while (status === 0) {
      status = mod._cs_step(handle, budget);
      steps++;
      last = json(mod._cs_progress_json(handle));
      if (onProgress) onProgress(last, status);
      assert.ok(steps < 5000, `solve did not finish for ${config}`);
    }
    return { status, steps, last, result: json(mod._cs_result_json(handle)) };
  } finally {
    mod._cs_free(handle);
  }
}

const checks = [];
function check(name, fn) {
  const t0 = performance.now();
  fn();
  const dt = performance.now() - t0;
  checks.push(name);
  console.log(`  ok  ${name} (${dt.toFixed(1)} ms)`);
}

console.log('WASM smoke test');

check('version and method registry', () => {
  assert.equal(mod.UTF8ToString(mod._cs_version()), '0.1.0');
  const reg = json(mod._cs_describe_methods_json());
  assert.deepEqual(
    reg.methods.map((m) => m.id),
    ['optimal', 'cfop', 'roux', 'zz', 'petrus', 'bld'],
  );
  assert.ok(reg.singleStages.some((s) => s.id === 'optimal'));
  assert.ok(reg.singleStages.some((s) => s.id === 'cmll'));
  assert.ok(reg.llPlans.includes('zbll'));
  assert.equal(reg.neutralityLabels?.fixed, 'White');
  assert.equal(reg.neutralityLabels?.opposite, 'White-Yellow');
  assert.equal(reg.neutralityLabels?.full, 'Full CN');
  assert.deepEqual(reg.searchDepths, ['off', 'normal', 'extended']);
});

check('parse scramble and facelets', () => {
  const scramble = "R U R' U' F2 L D B' R2 U2";
  const p = parseScramble(scramble);
  assert.equal(p.ok, true);
  assert.equal(p.value, 'UDRUUBFLBDLBURLBRLUDRUFRRBDDULDDFFRDLFRDLLUBFUFBFBRFBL');
  assert.equal(parseFacelets(p.value).value, p.value);
  assert.equal(parseFacelets('x'.repeat(54)).ok, false);
  assert.equal(parseScramble('R U Q').ok, false);
  const solved = parseScramble('');
  assert.equal(solved.value, 'UUUUUUUUURRRRRRRRRFFFFFFFFFDDDDDDDDDLLLLLLLLLBBBBBBBBB');
});

const scramble = "R U R' U' F2 L D B' R2 U2";
const facelets = parseScramble(scramble).value;

const presetCases = [
  ['CFOP OLL/PLL', 'method=cfop'],
  ['CFOP 2-look LL', 'method=cfop&ollLooks=2&pllLooks=2'],
  ['CFOP COLL→EPLL', 'method=cfop&llPlan=coll_epll'],
  ['CFOP OLLCP→EPLL', 'method=cfop&llPlan=ollcp_epll'],
  ['CFOP ZBLL', 'method=cfop&llPlan=zbll'],
  ['CFOP ZBLS→ZBLL', 'method=cfop&llPlan=zbls_zbll'],
  ['CFOP WV→PLL', 'method=cfop&llPlan=wv'],
  ['CFOP VHLS→COLL→EPLL', 'method=cfop&llPlan=vhls'],
  ['CFOP custom chain', 'method=cfop&llPlan=custom&customChain=eoll,ocll,cpll,epll'],
  ['CFOP stop after cross', 'method=cfop&stopAfter=cross'],
  ['CFOP opposite neutrality', 'method=cfop&neutrality=opposite'],
  ['Roux split LSE', 'method=roux'],
  ['Roux EOLR', 'method=roux&rouxEolr=1'],
  ['Roux right block', 'method=roux&rouxRightBlock=1'],
  ['Roux full neutrality', 'method=roux&neutrality=full'],
  ['ZZ EOLine', 'method=zz'],
  ['ZZ EOCross + COLL', 'method=zz&zzCross=1&llPlan=coll_epll'],
  ['Petrus', 'method=petrus'],
  ['Petrus opposite neutrality', 'method=petrus&neutrality=opposite'],
  ['BLD M2/OP', 'method=bld&bldM2Edges=1'],
  ['BLD Old Pochmann', 'method=bld&bldM2Edges=0'],
];

for (const [name, cfg] of presetCases) {
  check(name, () => {
    const { result } = solve(facelets, cfg);
    assert.equal(result.ok, true, `${cfg}: ${result.error}`);
    assert.equal(result.verified, true);
    assert.ok(result.moveCount > 0);
    assert.equal(result.complete, cfg.includes('stopAfter=') ? false : true);
    assert.ok(result.stages.length > 0);
    if (cfg.includes('stopAfter=cross')) {
      assert.equal(result.stages.at(-1).id, 'cross');
    }
  });
}

check('single-stage solves with preconditions', () => {
  const cross = solve(facelets, 'method=cfop&singleStage=cross').result;
  assert.equal(cross.ok, true, cross.error);
  assert.equal(cross.complete, false);
  assert.equal(cross.singleStage, 'cross');
  assert.equal(cross.stages.length, 1);
  // A scrambled cube does not satisfy the COLL precondition.
  const rejected = withStrings([facelets, 'method=cfop&singleStage=coll'], (pf, pc) => mod._cs_start(pf, pc));
  assert.equal(rejected, 0);
  assert.ok(mod.UTF8ToString(mod._cs_last_error()).includes('precondition'));
  // COLL applies to a solved cube with no moves required.
  const solvedFacelets = parseScramble('').value;
  const coll = solve(solvedFacelets, 'method=cfop&singleStage=coll').result;
  assert.equal(coll.ok, true, coll.error);
  assert.equal(coll.stages.length, 1);
  assert.equal(coll.moveCount, 0);
});

check('progress reports cold tables, search and verification', () => {
  let sawTable = false;
  let sawSearch = false;
  let sawDone = false;
  const { result } = solve(facelets, 'method=optimal&optimalMode=fast&metric=htm', 400000, (p) => {
    if (p.kind === 'table') {
      sawTable = true;
      assert.ok(p.tableTotal > 0);
      assert.ok(p.tableDone <= p.tableTotal);
    }
    if (p.kind === 'search') sawSearch = true;
    if (p.kind === 'done') {
      sawDone = true;
      assert.equal(p.done, true);
      assert.equal(p.message, 'verified');
    }
  });
  assert.equal(result.ok, true, result.error);
  assert.ok(sawTable, 'expected table generation progress');
  assert.ok(sawSearch, 'expected search progress');
  assert.ok(sawDone, 'expected done progress');
});

check('optimal Fast + Proven optimal (HTM and QTM)', () => {
  const fast = solve(facelets, 'method=optimal&optimalMode=fast&metric=htm', 400000).result;
  assert.equal(fast.ok, true, fast.error);
  assert.equal(fast.verified, true);
  const proven = solve(facelets, 'method=optimal&optimalMode=optimal&metric=htm', 400000).result;
  assert.equal(proven.ok, true, proven.error);
  assert.ok(proven.htm <= fast.htm, 'proven optimal should not exceed fast solution');
  const qtm = solve(facelets, 'method=optimal&optimalMode=optimal&metric=qtm', 400000).result;
  assert.equal(qtm.ok, true, qtm.error);
  assert.equal(qtm.verified, true);
  assert.ok(qtm.qtm >= qtm.htm && qtm.qtm > 0);
  const single = solve(facelets, 'method=optimal&singleStage=optimal&optimalMode=fast', 400000).result;
  assert.equal(single.ok, true, single.error);
  assert.equal(single.complete, false);
  const singleQtm = solve(facelets, 'method=optimal&singleStage=optimal&optimalMode=optimal&metric=qtm', 400000).result;
  assert.equal(singleQtm.ok, true, singleQtm.error);
});

check('plan previews and stop choices', () => {
  const cfop = plan('method=cfop&llPlan=oll_pll');
  assert.equal(cfop.ok, true);
  const stopIds = cfop.stopChoices.map((c) => c.id);
  assert.deepEqual(stopIds, ['cross', 'f2l', 'oll', 'pll']);
  const truncated = plan('method=cfop&stopAfter=f2l');
  assert.equal(truncated.truncated, true);
  assert.equal(truncated.requestedStop, 'f2l');
  assert.equal(truncated.stages.at(-1).id, 'f2l');
  const rouxStops = plan('method=roux').stopChoices.map((c) => c.id);
  assert.deepEqual(rouxStops, ['fb', 'sb', 'cmll', 'lse_eo', 'lse_ulur', 'lse_l4e']);
  const eolrStops = plan('method=roux&rouxEolr=1').stopChoices.map((c) => c.id);
  assert.ok(eolrStops.includes('eolr') && !eolrStops.includes('lse_eo'));
  const single = plan('method=roux&singleStage=cmll');
  assert.equal(single.singleStage, true);
  assert.deepEqual(single.stages.map((s) => s.id), ['cmll']);
  const invalid = plan('method=cfop&llPlan=custom&customChain=zbll,eoll');
  assert.equal(invalid.ok, false);
  assert.ok(invalid.error.length > 0);
  const conflict = plan('method=cfop&singleStage=cross&stopAfter=f2l');
  assert.equal(conflict.ok, false);
});

check('neutrality aliases, white-bottom frame and search depth', () => {
  const off = solve(facelets, 'method=cfop&searchDepth=off').result;
  const normal = solve(facelets, 'method=cfop&searchDepth=normal').result;
  const extended = solve(facelets, 'method=cfop&searchDepth=extended').result;
  for (const r of [off, normal, extended]) {
    assert.equal(r.ok, true, r.error);
    assert.equal(r.verified, true);
  }
  assert.equal(off.searchDepth, 'off');
  assert.equal(off.solutionsFound, 1);
  assert.ok(normal.solutionsFound >= 2 && normal.solutionsFound <= 4);
  assert.ok(extended.solutionsFound >= 2 && extended.solutionsFound <= 8);
  assert.ok(extended.solutionsFound >= normal.solutionsFound);
  assert.ok(normal.htm <= off.htm, 'normal search should keep or improve the primary solve');
  assert.ok(extended.htm <= normal.htm, 'extended search should keep or improve normal');
  const alias = solve(facelets, 'method=cfop&neutrality=white-yellow&searchDepth=off').result;
  assert.equal(alias.ok, true, alias.error);
  assert.equal(alias.neutrality, 'opposite');
  assert.equal(alias.neutralityLabel, 'White-Yellow');
  const white = solve(facelets, 'method=cfop&neutrality=white&searchDepth=off').result;
  assert.equal(white.neutrality, 'fixed');
  assert.equal(white.neutralityLabel, 'White');

  // U leaves the physical yellow (D) cross solved but scrambles white (U).
  // Fixed White neutrality must work in the white-bottom frame, so the cross
  // solution is non-empty; White-Yellow can choose the solved yellow cross.
  const uFacelets = parseScramble('U').value;
  const whiteCross = solve(
    uFacelets,
    'method=cfop&stopAfter=cross&searchDepth=off',
  ).result;
  assert.equal(whiteCross.ok, true, whiteCross.error);
  assert.ok(whiteCross.moveCount > 0, 'White neutrality solves the white cross');
  const wyCross = solve(
    uFacelets,
    'method=cfop&stopAfter=cross&neutrality=white-yellow&searchDepth=off',
  ).result;
  assert.equal(wyCross.ok, true, wyCross.error);
  assert.equal(wyCross.moveCount, 0, 'White-Yellow can use the solved yellow cross');
});

check('BLD memo and execution groups', () => {
  const { result } = solve(facelets, 'method=bld&bldM2Edges=1');
  assert.ok(result.bld);
  assert.ok(result.bld.edgeLetters >= 0 && result.bld.cornerLetters >= 0);
  assert.ok(result.bld.edgeMemo.length === result.bld.edgeLetters);
  assert.ok(result.bld.cornerMemo.length === result.bld.cornerLetters);
  assert.ok(result.bld.groups.length > 0);
  assert.ok(result.bld.groups.some((g) => g.includes('M2') || g.toLowerCase().includes('edge')));
  assert.ok(result.bld.groups.some((g) => g.toLowerCase().includes('corner')));
  assert.ok(result.bld.parity === true || result.bld.parity === false);
});

check('cancellation', () => {
  const handle = withStrings([facelets, 'method=optimal&optimalMode=optimal&metric=htm'], (pf, pc) =>
    mod._cs_start(pf, pc),
  );
  assert.ok(handle > 0);
  const first = mod._cs_step(handle, 1000);
  assert.equal(first, 0);
  mod._cs_cancel(handle);
  const after = mod._cs_step(handle, 1000);
  assert.equal(after, 2);
  const result = json(mod._cs_result_json(handle));
  assert.equal(result.ok, false);
  assert.equal(result.error, 'cancelled');
  mod._cs_free(handle);
});

check('invalid start reports last error', () => {
  const h = withStrings(['not-facelets', 'method=cfop'], (pf, pc) => mod._cs_start(pf, pc));
  assert.equal(h, 0);
  assert.ok(mod.UTF8ToString(mod._cs_last_error()).length > 0);
});

mod._free(outBuf);
mod._free(errBuf);
console.log(`\nAll ${checks.length} WASM smoke checks passed.`);
