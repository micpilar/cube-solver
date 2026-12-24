/// <reference lib="webworker" />
import type {
  MethodsRegistry,
  PlanPreview,
  PuzzleDescriptor,
  PuzzlesRegistry,
  SolveConfig,
  SolveResult,
} from './types';

interface WasmModule {
  HEAPU8: Uint8Array;
  _malloc(size: number): number;
  _free(ptr: number): void;
  lengthBytesUTF8(str: string): number;
  stringToUTF8(str: string, ptr: number, maxBytes: number): void;
  UTF8ToString(ptr: number): string;
  _cs_version(): number;
  _cs_describe_methods_json(): number;
  _cs_puzzles_json(): number;
  _cs_last_error(): number;
  _cs_plan_json(cfg: number): number;
  _cs_parse_scramble(text: number, out: number, outCap: number, err: number, errCap: number): number;
  _cs_parse_puzzle_scramble(
    puzzle: number,
    text: number,
    out: number,
    outCap: number,
    err: number,
    errCap: number,
  ): number;
  _cs_parse_puzzle_scramble_size(
    puzzle: number,
    size: number,
    text: number,
    out: number,
    outCap: number,
    err: number,
    errCap: number,
  ): number;
  _cs_random_scramble(
    puzzle: number,
    length: number,
    out: number,
    outCap: number,
    err: number,
    errCap: number,
  ): number;
  _cs_random_scramble_size(
    puzzle: number,
    size: number,
    length: number,
    out: number,
    outCap: number,
    err: number,
    errCap: number,
  ): number;
  _cs_parse_facelets(text: number, out: number, outCap: number, err: number, errCap: number): number;
  _cs_start(state: number, cfg: number): number;
  _cs_step(handle: number, budget: number): number;
  _cs_cancel(handle: number): void;
  _cs_free(handle: number): void;
  _cs_progress_json(handle: number): number;
  _cs_result_json(handle: number): number;
}

const ctx = self as unknown as DedicatedWorkerGlobalScope;
const BASE = import.meta.env.BASE_URL || '/cube-solver/';
const STATE_BUF_CAP = 512;
const ERR_BUF_CAP = 1024;

let mod: WasmModule | null = null;
let stateBuf = 0;
let stateBufCap = 0;
let errBuf = 0;
let puzzlesMeta: PuzzlesRegistry | null = null;
let activeHandle = 0;
let running = false;
let activeIsOptimal = false;
let sliceTimer: ReturnType<typeof setTimeout> | null = null;
let lastProgressAt = 0;
let lastProgressKey = '';

function post(msg: unknown): void {
  ctx.postMessage(msg);
}

function withString<T>(s: string, fn: (ptr: number) => T): T {
  if (!mod) throw new Error('WASM module is not loaded');
  const len = mod.lengthBytesUTF8(s) + 1;
  const ptr = mod._malloc(len);
  try {
    mod.stringToUTF8(s, ptr, len);
    return fn(ptr);
  } finally {
    mod._free(ptr);
  }
}

function withTwoStrings<T>(a: string, b: string, fn: (pa: number, pb: number) => T): T {
  return withString(a, (pa) => withString(b, (pb) => fn(pa, pb)));
}

function sanitizeValue(v: unknown, fallback: string): string {
  return String(v ?? fallback).replace(/&/g, ' ');
}

function puzzleDescriptor(puzzle: string): PuzzleDescriptor | null {
  return puzzlesMeta?.puzzles.find((p) => p.id === puzzle) ?? null;
}

function configToText(c: Partial<SolveConfig>): string {
  const puzzle = String(c.puzzle ?? '3x3');
  let entries: [string, string][];
  if (puzzle === '3x3') {
    entries = [
      ['puzzle', '3x3'],
      ['method', String(c.method ?? 'cfop')],
      ['neutrality', String(c.neutrality ?? 'fixed')],
      ['searchDepth', String(c.searchDepth ?? 'normal')],
      ['rouxRightBlock', c.rouxRightBlock ? '1' : '0'],
      ['metric', String(c.metric ?? 'HTM').toLowerCase()],
      ['optimalMode', String(c.optimalMode ?? 'fast')],
      ['llPlan', sanitizeValue(c.llPlan, 'oll_pll')],
      ['ollLooks', String(c.ollLooks ?? 1)],
      ['pllLooks', String(c.pllLooks ?? 1)],
      ['customChain', sanitizeValue(c.customChain, '')],
      ['zzCross', c.zzCross ? '1' : '0'],
      ['rouxEolr', c.rouxEolr ? '1' : '0'],
      ['stopAfter', sanitizeValue(c.stopAfter, '')],
      ['singleStage', sanitizeValue(c.singleStage, '')],
      ['bldM2Edges', c.bldM2Edges === false ? '0' : '1'],
      ['timeLimitMs', String(c.timeLimitMs ?? 0)],
      ['nodeLimit', String(c.nodeLimit ?? 0)],
    ];
  } else {
    const desc = puzzleDescriptor(puzzle);
    const method = String(c.method ?? '');
    const md = desc?.methods.find((m) => m.id === method);
    const allowed = new Set(md?.options ?? []);
    entries = [['puzzle', puzzle]];
    if (desc?.arbitrarySize && c.size && c.size > 0) {
      entries.push(['size', String(c.size)]);
    }
    if (method) entries.push(['method', method]);
    entries.push(
      ['stopAfter', sanitizeValue(c.stopAfter, '')],
      ['singleStage', sanitizeValue(c.singleStage, '')],
      ['timeLimitMs', String(c.timeLimitMs ?? 0)],
      ['nodeLimit', String(c.nodeLimit ?? 0)],
    );
    if (allowed.has('metric')) {
      entries.push(['metric', String(c.metric ?? 'HTM').toLowerCase() === 'qtm' ? 'qtm' : 'htm']);
    }
    if (allowed.has('optimalMode')) {
      entries.push(['optimalMode', c.optimalMode === 'optimal' ? 'optimal' : 'fast']);
    }
    if (allowed.has('llPlan')) {
      entries.push(['llPlan', sanitizeValue(c.llPlan, 'oll_pll')]);
    }
    if (allowed.has('parity')) {
      entries.push(['parity', c.parity === false ? 'false' : 'true']);
    }
  }
  return entries.map(([k, v]) => `${k}=${v}`).join('&');
}

function stateCapacityFor(puzzle: string, size: number): number {
  if (puzzle === '3x3' || puzzle === 'sq1') return STATE_BUF_CAP;
  const desc = puzzleDescriptor(puzzle);
  let n = 0;
  if (desc?.arbitrarySize) n = size;
  else if (desc?.fixedSize) n = desc.fixedSize;
  else if (size >= 2) n = size;
  if (Number.isSafeInteger(n) && n >= 2) return Math.max(STATE_BUF_CAP, 6 * n * n + 1);
  return STATE_BUF_CAP;
}

function ensureStateBuffer(cap: number): boolean {
  if (!mod) return false;
  if (cap <= stateBufCap) return true;
  // Guard against accidental multi-gigabyte allocations in the browser while
  // still allowing very large cube sizes that fit comfortably in memory.
  if (!Number.isFinite(cap) || cap <= 0 || cap > 64 * 1024 * 1024) return false;
  const ptr = mod._malloc(cap);
  if (!ptr) return false;
  if (stateBuf) mod._free(stateBuf);
  stateBuf = ptr;
  stateBufCap = cap;
  return true;
}

function sizeArgumentFor(puzzle: string, size: number): number {
  const desc = puzzleDescriptor(puzzle);
  if (desc?.arbitrarySize) return size > 0 && Number.isSafeInteger(size) ? size : 0;
  return 0;
}

function parseProgress(): import('./types').ProgressEvent | null {
  if (!mod || !activeHandle) return null;
  try {
    return JSON.parse(mod.UTF8ToString(mod._cs_progress_json(activeHandle))) as import('./types').ProgressEvent;
  } catch {
    return null;
  }
}

function postProgress(force: boolean): void {
  const p = parseProgress();
  if (!p) return;
  const key = `${p.kind}|${p.stageId}|${p.phase}|${p.done}|${p.cancelled}`;
  const now = performance.now();
  if (!force && key === lastProgressKey && now - lastProgressAt < 55) return;
  lastProgressAt = now;
  lastProgressKey = key;
  post({ type: 'progress', progress: p });
}

function releaseActive(): void {
  if (sliceTimer !== null) {
    clearTimeout(sliceTimer);
    sliceTimer = null;
  }
  if (mod && activeHandle) {
    mod._cs_free(activeHandle);
  }
  activeHandle = 0;
  running = false;
}

function abortActiveSilently(): void {
  if (!mod) return;
  if (activeHandle) {
    mod._cs_cancel(activeHandle);
    // Transition the session to Cancelled so no work remains before freeing.
    mod._cs_step(activeHandle, 1);
  }
  releaseActive();
}

function completeSolve(): void {
  if (!mod || !activeHandle) return;
  const h = activeHandle;
  const result = JSON.parse(mod.UTF8ToString(mod._cs_result_json(h))) as SolveResult;
  if (sliceTimer !== null) {
    clearTimeout(sliceTimer);
    sliceTimer = null;
  }
  mod._cs_free(h);
  activeHandle = 0;
  running = false;
  post({ type: 'result', result });
}

function runSlice(): void {
  sliceTimer = null;
  if (!mod || !running || !activeHandle) return;
  const budget = activeIsOptimal ? 400000 : 2000000;
  const status = mod._cs_step(activeHandle, budget);
  const p = parseProgress();
  const transition = !p || p.kind === 'stage' || p.phase === 'done' || p.done || status !== 0;
  postProgress(status !== 0 || transition);
  if (status === 0) {
    sliceTimer = setTimeout(runSlice, 0);
  } else {
    completeSolve();
  }
}

function startSolve(state: string, config: Partial<SolveConfig>): void {
  if (!mod) return;
  abortActiveSilently();
  const handle = withTwoStrings(state, configToText(config), (ps, pc) => mod!._cs_start(ps, pc));
  if (!handle) {
    const error = mod.UTF8ToString(mod._cs_last_error());
    post({ type: 'result', result: { ok: false, error, exitCode: 2 } as SolveResult });
    return;
  }
  activeHandle = handle;
  running = true;
  const puzzle = String(config.puzzle ?? '3x3');
  activeIsOptimal =
    puzzle === '3x3' && (config.method === 'optimal' || config.singleStage === 'optimal');
  lastProgressAt = 0;
  lastProgressKey = '';
  postProgress(true);
  sliceTimer = setTimeout(runSlice, 0);
}

function handleParse(
  kind: string,
  text: string,
  puzzle: string,
  size: number,
): { ok: boolean; state?: string; error?: string } {
  if (!mod) return { ok: false, error: 'WASM module is not loaded' };
  const cap = stateCapacityFor(puzzle, size);
  if (!ensureStateBuffer(cap)) {
    return { ok: false, error: 'State output buffer is too large for the browser engine' };
  }
  let ok = 0;
  if (puzzle === '3x3' && kind === 'scramble') {
    ok = withString(text, (ptr) =>
      mod!._cs_parse_scramble(ptr, stateBuf, stateBufCap, errBuf, ERR_BUF_CAP),
    );
  } else if (puzzle === '3x3' && kind === 'facelets') {
    ok = withString(text, (ptr) =>
      mod!._cs_parse_facelets(ptr, stateBuf, stateBufCap, errBuf, ERR_BUF_CAP),
    );
  } else {
    const sizeArg = sizeArgumentFor(puzzle, size);
    ok = withTwoStrings(puzzle, text, (pp, pt) =>
      mod!._cs_parse_puzzle_scramble_size(
        pp,
        sizeArg,
        pt,
        stateBuf,
        stateBufCap,
        errBuf,
        ERR_BUF_CAP,
      ),
    );
  }
  if (!ok) return { ok: false, error: mod.UTF8ToString(errBuf) };
  return { ok: true, state: mod.UTF8ToString(stateBuf) };
}

function handleRandom(
  puzzle: string,
  length: number,
  size: number,
): { ok: boolean; scramble?: string; state?: string; error?: string } {
  if (!mod) return { ok: false, error: 'WASM module is not loaded' };
  const cap = stateCapacityFor(puzzle, size);
  if (!ensureStateBuffer(cap)) {
    return { ok: false, error: 'State output buffer is too large for the browser engine' };
  }
  const len = length > 0 ? length : puzzle === 'sq1' ? 16 : 20;
  let ok = 0;
  if (puzzle === '3x3') {
    ok = withString(puzzle, (pp) =>
      mod!._cs_random_scramble(pp, len, stateBuf, stateBufCap, errBuf, ERR_BUF_CAP),
    );
  } else {
    const sizeArg = sizeArgumentFor(puzzle, size);
    ok = withString(puzzle, (pp) =>
      mod!._cs_random_scramble_size(
        pp,
        sizeArg,
        len,
        stateBuf,
        stateBufCap,
        errBuf,
        ERR_BUF_CAP,
      ),
    );
  }
  if (!ok) return { ok: false, error: mod.UTF8ToString(errBuf) };
  const scramble = mod.UTF8ToString(stateBuf);
  const parsed = handleParse('scramble', scramble, puzzle, size);
  if (!parsed.ok || !parsed.state) {
    return { ok: false, error: parsed.error ?? 'Could not parse generated scramble' };
  }
  return { ok: true, scramble, state: parsed.state };
}

async function init(): Promise<void> {
  try {
    const glueUrl = new URL(`${BASE}wasm/cube_solver.js`, ctx.location.origin).href;
    const glue = (await import(/* @vite-ignore */ glueUrl)) as {
      default?: (opts: Record<string, unknown>) => Promise<WasmModule>;
    };
    const factory = glue.default ?? (glue as unknown as (opts: Record<string, unknown>) => Promise<WasmModule>);
    const instance = await factory({
      locateFile: (file: string) => new URL(file, glueUrl).href,
      print: () => {},
      printErr: () => {},
    });
    mod = instance;
    stateBuf = mod._malloc(STATE_BUF_CAP);
    stateBufCap = stateBuf ? STATE_BUF_CAP : 0;
    errBuf = mod._malloc(ERR_BUF_CAP);
    const version = mod.UTF8ToString(mod._cs_version());
    const methods = JSON.parse(mod.UTF8ToString(mod._cs_describe_methods_json())) as MethodsRegistry;
    const puzzles = JSON.parse(mod.UTF8ToString(mod._cs_puzzles_json())) as PuzzlesRegistry;
    puzzlesMeta = puzzles;
    post({ type: 'ready', version, methods, puzzles });
  } catch (err) {
    post({ type: 'init-error', error: err instanceof Error ? err.message : String(err) });
  }
}

ctx.onmessage = (ev: MessageEvent) => {
  const msg = ev.data as Record<string, unknown>;
  if (!mod) {
    if (msg.type === 'parse') {
      post({ type: 'parsed', requestId: msg.requestId, ok: false, error: 'Engine is still loading' });
    } else if (msg.type === 'plan') {
      post({ type: 'plan', requestId: msg.requestId, plan: { ok: false, error: 'Engine is still loading' } });
    } else if (msg.type === 'random') {
      post({
        type: 'random',
        requestId: msg.requestId,
        ok: false,
        error: 'Engine is still loading',
      });
    } else if (msg.type === 'solve') {
      post({ type: 'result', result: { ok: false, error: 'Engine is still loading' } });
    }
    return;
  }
  try {
    switch (msg.type) {
      case 'parse': {
        const res = handleParse(
          String(msg.kind ?? 'scramble'),
          String(msg.text ?? ''),
          String(msg.puzzle ?? '3x3'),
          Number(msg.size ?? 0),
        );
        post({ type: 'parsed', requestId: msg.requestId, ...res });
        break;
      }
      case 'random': {
        const res = handleRandom(
          String(msg.puzzle ?? '3x3'),
          Number(msg.length ?? 0),
          Number(msg.size ?? 0),
        );
        post({ type: 'random', requestId: msg.requestId, ...res });
        break;
      }
      case 'plan': {
        const cfgText = configToText((msg.config ?? {}) as Partial<SolveConfig>);
        const plan = withString(cfgText, (ptr) =>
          JSON.parse(mod!.UTF8ToString(mod!._cs_plan_json(ptr))) as PlanPreview,
        );
        post({ type: 'plan', requestId: msg.requestId, plan });
        break;
      }
      case 'solve': {
        startSolve(
          String(msg.state ?? msg.facelets ?? ''),
          (msg.config ?? {}) as Partial<SolveConfig>,
        );
        break;
      }
      case 'cancel': {
        if (running && activeHandle && mod) {
          mod._cs_cancel(activeHandle);
          mod._cs_step(activeHandle, 1);
          postProgress(true);
          completeSolve();
        }
        break;
      }
      default:
        break;
    }
  } catch (err) {
    const error = err instanceof Error ? err.message : String(err);
    post({ type: 'error', error });
  }
};

void init();
