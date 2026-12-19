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
  assert.equal(ps['3x3'].status, 'implemented');
  assert.equal(ps['sq1'].status, 'implemented');
  assert.equal(ps['sq1'].renderer, 'sq1');
  assert.equal(ps['nxn'].arbitrarySize, true);
  for (const id of ['2x2', '4x4', 'nxn', 'skewb', 'clock', 'megaminx', 'pyraminx', 'fto']) {
    assert.equal(ps[id].status, 'planned', id);
    assert.equal(ps[id].implemented, false, id);
  }
  const sq1 = Object.fromEntries(ps['sq1'].methods.map((m) => [m.id, m]));
  assert.equal(sq1.lin.beta, false);
  assert.equal(sq1.vandenbergh.beta, false);
  for (const p of reg.puzzles) {
    if (!p.implemented) continue;
    for (const m of p.methods) assert.equal(m.beta, false, `${p.id}/${m.id} still beta`);
  }
  assert.deepEqual(sq1.vandenbergh.stages.map((x) => x.id), ['cubeshape', 'co', 'eo', 'cp', 'ep']);
  assert.deepEqual(sq1.lin.stages.map((x) => x.id), ['cubeshape', 'obl', 'pbl']);
  assert.equal(ps['4x4'].methods.find((m) => m.id === 'yau').beta, true);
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
  assert.equal(randomScramble('nope', 10).ok, false);
  assert.equal(randomScramble('2x2', 10).ok, false);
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
  assert.equal(plan('puzzle=2x2').ok, false);
  assert.equal(plan('puzzle=nxn&size=100000').ok, false);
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
  assert.equal(mod._cs_step(handle, 0), 0);
  mod._cs_cancel(handle);
  assert.equal(mod._cs_step(handle, 1000), 2);
  const cancelled = json(mod._cs_result_json(handle));
  assert.equal(cancelled.ok, false);
  assert.equal(cancelled.error, 'cancelled');
  mod._cs_free(handle);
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
