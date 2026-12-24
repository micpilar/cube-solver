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

const outBuf = mod._malloc(512);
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

function parsePuzzleScramble(puzzle, text) {
  return withStrings([puzzle, text], (pp, pt) => {
    const ok = mod._cs_parse_puzzle_scramble(pp, pt, outBuf, 512, errBuf, 1024);
    return { ok: Boolean(ok), value: ok ? mod.UTF8ToString(outBuf) : mod.UTF8ToString(errBuf) };
  });
}

function randomScramble(puzzle, length) {
  return withStrings([puzzle], (pp) => {
    const ok = mod._cs_random_scramble(pp, length, outBuf, 512, errBuf, 1024);
    return { ok: Boolean(ok), value: ok ? mod.UTF8ToString(outBuf) : mod.UTF8ToString(errBuf) };
  });
}

function parsePuzzleScrambleSize(puzzle, size, text) {
  return withStrings([puzzle, text], (pp, pt) => {
    const ok = mod._cs_parse_puzzle_scramble_size(pp, size, pt, outBuf, 1024, errBuf, 1024);
    return { ok: Boolean(ok), value: ok ? mod.UTF8ToString(outBuf) : mod.UTF8ToString(errBuf) };
  });
}

function randomScrambleSize(puzzle, size, length) {
  return withStrings([puzzle], (pp) => {
    const ok = mod._cs_random_scramble_size(pp, size, length, outBuf, 1024, errBuf, 1024);
    return { ok: Boolean(ok), value: ok ? mod.UTF8ToString(outBuf) : mod.UTF8ToString(errBuf) };
  });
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

check('multi-puzzle registry and planned entries', () => {
  const reg = json(mod._cs_puzzles_json());
  assert.equal(reg.puzzles.length, 10);
  const ps = Object.fromEntries(reg.puzzles.map((p) => [p.id, p]));
  for (const id of ['3x3', 'sq1', '2x2', '4x4', 'nxn']) {
    assert.equal(ps[id].status, 'implemented', id);
    assert.equal(ps[id].implemented, true, id);
  }
  assert.equal(ps['sq1'].renderer, 'sq1');
  for (const id of ['2x2', '4x4', 'nxn']) {
    assert.equal(ps[id].renderer, 'cube3d', id);
  }
  assert.equal(ps['nxn'].arbitrarySize, true);
  assert.equal(ps['2x2'].fixedSize, 2);
  assert.equal(ps['4x4'].fixedSize, 4);
  for (const id of ['skewb', 'clock', 'megaminx', 'pyraminx', 'fto']) {
    assert.equal(ps[id].status, 'planned', id);
    assert.equal(ps[id].implemented, false, id);
    for (const m of ps[id].methods) assert.equal(m.implemented, false, `${id}/${m.id}`);
  }
  const sq1 = Object.fromEntries(ps['sq1'].methods.map((m) => [m.id, m]));
  assert.equal(sq1.lin.beta, false);
  assert.equal(sq1.vandenbergh.beta, false);
  const cube2 = Object.fromEntries(ps['2x2'].methods.map((m) => [m.id, m]));
  for (const m of Object.values(cube2)) {
    assert.equal(m.beta, false, `2x2/${m.id} beta`);
    assert.equal(m.implemented, true, `2x2/${m.id} unimplemented`);
  }
  assert.deepEqual(cube2.optimal.stages.map((x) => x.id), ['optimal']);
  assert.deepEqual(cube2.ortega.stages.map((x) => x.id), ['face', 'oll', 'pbl']);
  assert.deepEqual(cube2.lbl.stages.map((x) => x.id), ['first_layer', 'oll', 'pll']);
  const cube4 = Object.fromEntries(ps['4x4'].methods.map((m) => [m.id, m]));
  assert.deepEqual(cube4.reduction.stages.map((x) => x.id), ['centers', 'edge_pairing', 'three_by_three']);
  assert.deepEqual(cube4.yau.stages.map((x) => x.id),
    ['first_centers', 'cross_edges', 'remaining_centers', 'edge_pairing', 'three_by_three']);
  assert.equal(cube4.reduction.beta, false);
  assert.equal(cube4.yau.beta, true);
  const cubeN = Object.fromEntries(ps['nxn'].methods.map((m) => [m.id, m]));
  assert.equal(cubeN.reduction.beta, false);
  assert.equal(cubeN.beginner.beta, false);
  assert.equal(cubeN.yau.beta, true);
  assert.deepEqual(cubeN.beginner.stages.map((x) => x.id), ['centers', 'edge_pairing', 'three_by_three']);
  assert.deepEqual(cubeN.reduction.stages.map((x) => x.id), ['centers', 'edge_pairing', 'reduce_to_3x3']);
  const betaMethods = new Set(['4x4/yau', 'nxn/yau', 'clock/7simul']);
  for (const p of reg.puzzles) {
    for (const m of p.methods) {
      if (!p.implemented) continue;
      assert.equal(m.implemented, true, `${p.id}/${m.id} unimplemented`);
      assert.equal(m.beta, betaMethods.has(`${p.id}/${m.id}`), `${p.id}/${m.id} beta policy`);
    }
  }
  assert.deepEqual(sq1.vandenbergh.stages.map((x) => x.id), ['cubeshape', 'co', 'eo', 'cp', 'ep']);
  assert.deepEqual(sq1.lin.stages.map((x) => x.id), ['cubeshape', 'obl', 'pbl']);
  assert.equal(ps['clock'].methods.find((m) => m.id === '7simul').beta, true);
});

check('puzzle-aware parsing and random scrambles', () => {
  const parsed = parsePuzzleScramble('sq1', '(-2,-1)/(3,0)/(-4,-3)/');
  assert.equal(parsed.ok, true, parsed.value);
  assert.equal(parsed.value, '22566799adde00bbc1ff83440');
  const canonical = parsePuzzleScramble('sq1', parsed.value);
  assert.equal(canonical.ok, true);
  assert.equal(canonical.value, parsed.value);
  const solved = parsePuzzleScramble('sq1', '');
  assert.equal(solved.ok, true);
  assert.equal(solved.value, '001223445667899abbcddeff1');
  const bad = parsePuzzleScramble('sq1', '(2,0)/');
  assert.equal(bad.ok, false);
  assert.ok(bad.value.includes('slash'));
  const unknown = parsePuzzleScramble('nope', '');
  assert.equal(unknown.ok, false);

  const cube = parsePuzzleScramble('3x3', scramble);
  assert.equal(cube.ok, true);
  assert.equal(cube.value, facelets);

  for (const [puzzle, len] of [['sq1', 16], ['sq1', 4], ['3x3', 20]]) {
    const scr = randomScramble(puzzle, len);
    assert.equal(scr.ok, true, scr.value);
    assert.ok(scr.value.length > 0);
    const state = parsePuzzleScramble(puzzle, scr.value);
    assert.equal(state.ok, true, state.value);
    if (puzzle === 'sq1') assert.equal(state.value.length, 25);
    else assert.equal(state.value.length, 54);
  }
  for (const [puzzle, len, chars] of [['2x2', 10, 24], ['4x4', 20, 96]]) {
    const scr = randomScramble(puzzle, len);
    assert.equal(scr.ok, true, scr.value);
    const state = parsePuzzleScramble(puzzle, scr.value);
    assert.equal(state.ok, true, state.value);
    assert.equal(state.value.length, chars);
  }
  // Arbitrary NxN parsing and random scrambles use the resolution-aware exports.
  for (const [N, len] of [[3, 10], [5, 24], [7, 32]]) {
    const solved = parsePuzzleScrambleSize('nxn', N, '');
    assert.equal(solved.ok, true, solved.value);
    assert.equal(solved.value.length, 6 * N * N);
    const scr = randomScrambleSize('nxn', N, len);
    assert.equal(scr.ok, true, scr.value);
    assert.ok(scr.value.length > 0);
    const state = parsePuzzleScrambleSize('nxn', N, scr.value);
    assert.equal(state.ok, true, state.value);
    assert.equal(state.value.length, 6 * N * N);
    assert.equal(parsePuzzleScrambleSize('nxn', N, state.value).value, state.value);
  }
  assert.equal(parsePuzzleScrambleSize('2x2', 0, '').value,
    'UUUURRRRFFFFDDDDLLLLBBBB');
  assert.equal(parsePuzzleScrambleSize('2x2', 3, '').ok, false);
  assert.equal(parsePuzzleScrambleSize('nxn', 0, '').ok, false);
  assert.equal(parsePuzzleScrambleSize('nxn', 1, '').ok, false);
  assert.equal(parsePuzzleScrambleSize('nxn', 1, 'R').value.includes('at least 2'), true);
  assert.equal(randomScramble('nxn', 10).ok, false);
  assert.equal(randomScrambleSize('nxn', 1, 10).ok, false);
  assert.equal(randomScrambleSize('nxn', 5, 10).ok, true);
  assert.equal(randomScramble('nope', 10).ok, false);
});

check('Square-1 plans and option validation', () => {
  const vdb = plan('puzzle=sq1');
  assert.equal(vdb.ok, true);
  assert.deepEqual(vdb.stages.map((s) => s.id), ['cubeshape', 'co', 'eo', 'cp', 'ep']);
  assert.deepEqual(vdb.stopChoices.map((s) => s.id), ['cubeshape', 'co', 'eo', 'cp', 'ep']);
  const lin = plan('puzzle=sq1&method=lin');
  assert.equal(lin.ok, true);
  assert.deepEqual(lin.stages.map((s) => s.id), ['cubeshape', 'obl', 'pbl']);
  const stopped = plan('puzzle=sq1&method=vandenbergh&stopAfter=cp');
  assert.equal(stopped.ok, true);
  assert.equal(stopped.truncated, true);
  assert.equal(stopped.requestedStop, 'cp');
  assert.deepEqual(stopped.stages.map((s) => s.id), ['cubeshape', 'co', 'eo', 'cp']);
  const single = plan('puzzle=sq1&singleStage=eo');
  assert.equal(single.ok, true);
  assert.equal(single.singleStage, true);
  assert.deepEqual(single.stages.map((s) => s.id), ['eo']);
  assert.equal(plan('puzzle=sq1&method=cfop').ok, false);
  assert.equal(plan('puzzle=sq1&singleStage=co&stopAfter=cp').ok, false);
  assert.equal(plan('puzzle=sq1&stopAfter=nope').ok, false);
  assert.equal(plan('puzzle=2x2').ok, true);
  assert.equal(plan('puzzle=nxn&size=100').ok, true);
  assert.equal(plan('puzzle=nxn&size=100000').ok, false, 'only addressability limit');
  assert.equal(plan('puzzle=nxn&size=2&method=yau').ok, true);
  const badSize = plan('puzzle=nxn&size=1');
  assert.equal(badSize.ok, false);
  assert.ok(badSize.error.includes('at least 2'));
  const cube = plan('puzzle=3x3&method=cfop&stopAfter=cross');
  assert.equal(cube.ok, true);
  assert.equal(cube.truncated, true);
});

check('Square-1 Vandenbergh solve', () => {
  const canonical = parsePuzzleScramble('sq1', '(-2,-1)/(3,0)/(-4,-3)/').value;
  const { result, last } = solve(canonical, 'puzzle=sq1&method=vandenbergh');
  assert.equal(last.kind, 'done');
  assert.equal(last.done, true);
  assert.equal(last.message, 'verified');
  assert.equal(result.ok, true, result.error);
  assert.equal(result.verified, true);
  assert.equal(result.solved, true);
  assert.equal(result.complete, true);
  assert.equal(result.puzzle, 'sq1');
  assert.equal(result.method, 'vandenbergh');
  assert.equal(result.beta, false);
  assert.deepEqual(result.plan, ['cubeshape', 'co', 'eo', 'cp', 'ep']);
  assert.deepEqual(result.stages.map((s) => s.id), result.plan);
  assert.equal(result.htm, result.qtm);
  assert.equal(result.htm, result.moveCount);
  assert.ok(result.solution.length > 0);
  assert.ok(result.stages.every((s) => s.moveCount === s.moves.length));
});

check('Square-1 Lin solve and human-independent JSON metadata', () => {
  const canonical = parsePuzzleScramble('sq1', '(-2,-1)/(3,0)/(-4,-3)/').value;
  const { result } = solve(canonical, 'puzzle=sq1&method=lin');
  assert.equal(result.ok, true, result.error);
  assert.equal(result.verified, true);
  assert.equal(result.solved, true);
  assert.equal(result.complete, true);
  assert.equal(result.method, 'lin');
  assert.equal(result.methodName, 'Lin');
  assert.equal(result.beta, false);
  assert.deepEqual(result.plan, ['cubeshape', 'obl', 'pbl']);
  assert.deepEqual(result.stages.map((s) => s.id), result.plan);
});

check('Square-1 stop-after, single-stage and precondition failure', () => {
  const canonical = parsePuzzleScramble('sq1', '(-2,-1)/(3,0)/(-4,-3)/').value;
  const stopped = solve(canonical, 'puzzle=sq1&stopAfter=cubeshape').result;
  assert.equal(stopped.ok, true, stopped.error);
  assert.equal(stopped.verified, true);
  assert.equal(stopped.complete, false);
  assert.equal(stopped.stopAfter, 'cubeshape');
  assert.deepEqual(stopped.plan, ['cubeshape']);
  assert.deepEqual(stopped.stages.map((s) => s.id), ['cubeshape']);
  const single = solve(canonical, 'puzzle=sq1&singleStage=cubeshape').result;
  assert.equal(single.ok, true, single.error);
  assert.equal(single.complete, false);
  assert.equal(single.singleStage, 'cubeshape');
  assert.deepEqual(single.plan, ['cubeshape']);
  const rejected = withStrings([canonical, 'puzzle=sq1&singleStage=co'], (pf, pc) =>
    mod._cs_start(pf, pc),
  );
  assert.equal(rejected, 0);
  const msg = mod.UTF8ToString(mod._cs_last_error());
  assert.ok(msg.includes('precondition failed'), msg);
  const badState = withStrings(['not a square-1 state', 'puzzle=sq1'], (pf, pc) =>
    mod._cs_start(pf, pc),
  );
  assert.equal(badState, 0);
});

check('Square-1 node limit and cancellation JSON', () => {
  const canonical = parsePuzzleScramble('sq1', '(-2,-1)/(3,0)/(-4,-3)/').value;
  const limited = solve(canonical, 'puzzle=sq1&nodeLimit=1');
  assert.equal(limited.status, 3);
  assert.equal(limited.result.ok, false);
  assert.equal(limited.result.exitCode, 4);
  assert.ok(limited.result.error.includes('node limit'));
  const handle = withStrings([canonical, 'puzzle=sq1&method=lin'], (pf, pc) => mod._cs_start(pf, pc));
  assert.ok(handle > 0);
  mod._cs_cancel(handle);
  assert.equal(mod._cs_step(handle, 1000), 2);
  const cancelled = json(mod._cs_result_json(handle));
  assert.equal(cancelled.ok, false);
  assert.equal(cancelled.error, 'cancelled');
  mod._cs_free(handle);
});

check('cube-family plans, options and arbitrary sizes', () => {
  const c2 = plan('puzzle=2x2&method=ortega');
  assert.equal(c2.ok, true, c2.error);
  assert.deepEqual(c2.stages.map((s) => s.id), ['face', 'oll', 'pbl']);
  assert.deepEqual(c2.stopChoices.map((s) => s.id), ['face', 'oll', 'pbl']);
  const c2lbl = plan('puzzle=2x2&method=lbl&stopAfter=oll');
  assert.equal(c2lbl.ok, true, c2lbl.error);
  assert.equal(c2lbl.truncated, true);
  assert.deepEqual(c2lbl.stages.map((s) => s.id), ['first_layer', 'oll']);
  assert.equal(plan('puzzle=2x2&method=ortega&metric=qtm').ok, false);
  assert.equal(plan('puzzle=2x2&method=optimal&metric=qtm&optimalMode=fast').ok, true);
  assert.equal(plan('puzzle=2x2&method=lbl&singleStage=oll').ok, true);
  assert.equal(plan('puzzle=2x2&method=optimal&singleStage=face').ok, false);

  const c4 = plan('puzzle=4x4&method=reduction&metric=qtm&optimalMode=fast&parity=0');
  assert.equal(c4.ok, true, c4.error);
  assert.deepEqual(c4.stages.map((s) => s.id), ['centers', 'edge_pairing', 'three_by_three']);
  const y4 = plan('puzzle=4x4&method=yau&stopAfter=remaining_centers');
  assert.equal(y4.ok, true, y4.error);
  assert.equal(y4.truncated, true);
  assert.deepEqual(y4.stages.map((s) => s.id), ['first_centers', 'cross_edges', 'remaining_centers']);
  assert.equal(plan('puzzle=4x4&method=yau&metric=qtm').ok, false);

  const big = plan('puzzle=nxn&size=9&method=reduction');
  assert.equal(big.ok, true, big.error);
  assert.deepEqual(big.stages.map((s) => s.id), ['centers', 'edge_pairing', 'reduce_to_3x3']);
  const singleCenter = plan('puzzle=nxn&size=5&method=beginner&singleStage=centers');
  assert.equal(singleCenter.ok, true, singleCenter.error);
  assert.equal(singleCenter.singleStage, true);
  assert.deepEqual(singleCenter.stages.map((s) => s.id), ['centers']);
  assert.equal(plan('puzzle=nxn&size=5&method=beginner&metric=qtm').ok, false);
  assert.equal(plan('puzzle=nxn&method=reduction').ok, false);
  assert.equal(plan('puzzle=2x2&size=4').ok, false);
});

check('cube-family parses, solves, stages and beta metadata', () => {
  const solved2 = parsePuzzleScramble('2x2', '');
  assert.equal(solved2.ok, true, solved2.value);
  assert.equal(solved2.value.length, 24);
  const scr2 = parsePuzzleScramble('2x2', "R U R' F2");
  assert.equal(scr2.ok, true, scr2.value);
  const optimal2 = solve(scr2.value, 'puzzle=2x2&method=optimal&metric=htm&optimalMode=fast').result;
  assert.equal(optimal2.ok, true, optimal2.error);
  assert.equal(optimal2.verified, true);
  assert.equal(optimal2.solved, true);
  assert.equal(optimal2.complete, true);
  assert.equal(optimal2.puzzle, '2x2');
  assert.equal(optimal2.size, 2);
  assert.equal(optimal2.beta, false);
  assert.deepEqual(optimal2.plan, ['optimal']);
  for (const method of ['ortega', 'lbl']) {
    const r = solve(scr2.value, `puzzle=2x2&method=${method}`).result;
    assert.equal(r.ok, true, `${method}: ${r.error}`);
    assert.equal(r.verified, true);
    assert.equal(r.solved, true);
    assert.equal(r.complete, true);
    assert.equal(r.method, method);
    assert.equal(r.beta, false);
    assert.ok(r.stages.every((s) => s.moves.length === s.moveCount));
    assert.equal(r.htm, r.moveCount);
  }
  const stopped2 = solve(scr2.value, 'puzzle=2x2&method=ortega&stopAfter=oll').result;
  assert.equal(stopped2.ok, true, stopped2.error);
  assert.equal(stopped2.complete, false);
  assert.equal(stopped2.stopAfter, 'oll');
  assert.deepEqual(stopped2.plan, ['face', 'oll']);
  const single2 = solve(scr2.value, 'puzzle=2x2&method=ortega&singleStage=face').result;
  assert.equal(single2.ok, true, single2.error);
  assert.equal(single2.complete, false);
  assert.equal(single2.singleStage, 'face');
  assert.deepEqual(single2.plan, ['face']);
  const noFace = parsePuzzleScramble('2x2', 'R U F');
  assert.equal(noFace.ok, true, noFace.value);
  const badPre = withStrings([noFace.value, 'puzzle=2x2&method=ortega&singleStage=oll'],
    (pf, pc) => mod._cs_start(pf, pc));
  assert.equal(badPre, 0);
  assert.ok(mod.UTF8ToString(mod._cs_last_error()).includes('precondition'));

  const scr4 = parsePuzzleScramble('4x4', 'R U 2R F2');
  assert.equal(scr4.ok, true, scr4.value);
  assert.equal(scr4.value.length, 96);
  for (const method of ['reduction', 'yau']) {
    const r = solve(scr4.value, `puzzle=4x4&method=${method}`).result;
    assert.equal(r.ok, true, `${method}: ${r.error}`);
    assert.equal(r.verified, true);
    assert.equal(r.solved, true);
    assert.equal(r.complete, true);
    assert.equal(r.puzzle, '4x4');
    assert.equal(r.size, 4);
    assert.equal(r.method, method);
    assert.equal(r.beta, method === 'yau');
    assert.equal(r.htm, r.moveCount);
    assert.ok(r.stages.every((s) => s.moves.length === s.moveCount));
  }
  const stopped4 = solve(scr4.value, 'puzzle=4x4&method=yau&stopAfter=remaining_centers').result;
  assert.equal(stopped4.ok, true, stopped4.error);
  assert.equal(stopped4.complete, false);
  assert.deepEqual(stopped4.plan, ['first_centers', 'cross_edges', 'remaining_centers']);
  const single4 = solve(scr4.value, 'puzzle=4x4&method=reduction&singleStage=centers').result;
  assert.equal(single4.ok, true, single4.error);
  assert.equal(single4.complete, false);
  assert.deepEqual(single4.plan, ['centers']);

  for (const [N, method, beta] of [[2, 'reduction', false], [3, 'beginner', false], [5, 'reduction', false],
    [5, 'yau', true], [5, 'beginner', false]]) {
    const solved = parsePuzzleScrambleSize('nxn', N, '');
    assert.equal(solved.ok, true, solved.value);
    assert.equal(solved.value.length, 6 * N * N);
    const scr = parsePuzzleScrambleSize('nxn', N, N === 2 ? 'R U' : 'R U 2R F2');
    assert.equal(scr.ok, true, scr.value);
    const r = solve(scr.value, `puzzle=nxn&size=${N}&method=${method}`).result;
    assert.equal(r.ok, true, `N=${N} ${method}: ${r.error}`);
    assert.equal(r.verified, true);
    assert.equal(r.solved, true);
    assert.equal(r.complete, true);
    assert.equal(r.puzzle, 'nxn');
    assert.equal(r.size, N);
    assert.equal(r.method, method);
    assert.equal(r.beta, beta);
    assert.equal(r.htm, r.moveCount);
    assert.ok(r.stages.length >= 3);
    assert.ok(r.stages.every((s) => s.moves.length === s.moveCount));
    if (method !== 'yau') {
      const stopped = solve(scr.value, `puzzle=nxn&size=${N}&method=${method}&stopAfter=centers`).result;
      assert.equal(stopped.ok, true, stopped.error);
      assert.equal(stopped.complete, false);
      assert.deepEqual(stopped.plan, ['centers']);
    } else {
      const stopped = solve(scr.value, `puzzle=nxn&size=${N}&method=${method}&stopAfter=first_centers`).result;
      assert.equal(stopped.ok, true, stopped.error);
      assert.equal(stopped.complete, false);
      assert.deepEqual(stopped.plan, ['first_centers']);
    }
  }
});

check('cube-family cancellation, node limit and error JSON', () => {
  const scr4 = parsePuzzleScramble('4x4', 'R U 2R F2');
  const handle = withStrings([scr4.value, 'puzzle=4x4&method=reduction'], (pf, pc) =>
    mod._cs_start(pf, pc),
  );
  assert.ok(handle > 0);
  mod._cs_cancel(handle);
  assert.equal(mod._cs_step(handle, 1000), 2);
  const cancelled = json(mod._cs_result_json(handle));
  assert.equal(cancelled.ok, false);
  assert.equal(cancelled.error, 'cancelled');
  assert.equal(cancelled.exitCode, 4);
  assert.equal(cancelled.puzzle, '4x4');
  mod._cs_free(handle);

  const limited = solve(scr4.value, 'puzzle=4x4&method=reduction&nodeLimit=1');
  assert.equal(limited.status, 3);
  assert.equal(limited.result.ok, false);
  assert.equal(limited.result.exitCode, 4);
  assert.ok(limited.result.error.includes('node limit'));

  const badOpt = withStrings([scr4.value, 'puzzle=4x4&method=yau&metric=qtm'], (pf, pc) =>
    mod._cs_start(pf, pc));
  assert.equal(badOpt, 0);
  const badSize = withStrings(['not-a-cube-state', 'puzzle=nxn&size=5'], (pf, pc) => mod._cs_start(pf, pc));
  assert.equal(badSize, 0);
});

check('legacy 3x3 ABI unchanged with explicit puzzle=3x3', () => {
  const a = solve(facelets, 'method=cfop&searchDepth=off').result;
  const b = solve(facelets, 'puzzle=3x3&method=cfop&searchDepth=off').result;
  assert.equal(a.ok, true, a.error);
  assert.equal(b.ok, true, b.error);
  assert.equal(a.solution, b.solution);
  assert.equal(a.htm, b.htm);
  assert.equal(a.puzzle, undefined);
  assert.equal(plan('puzzle=3x3&method=cfop').ok, true);
});

mod._free(outBuf);
mod._free(errBuf);
console.log(`\nAll ${checks.length} WASM smoke checks passed.`);
