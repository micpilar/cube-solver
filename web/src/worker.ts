/// <reference lib="webworker" />
import type { MethodsRegistry, PlanPreview, SolveConfig, SolveResult } from './types';

interface WasmModule {
  HEAPU8: Uint8Array;
  _malloc(size: number): number;
  _free(ptr: number): void;
  lengthBytesUTF8(str: string): number;
  stringToUTF8(str: string, ptr: number, maxBytes: number): void;
  UTF8ToString(ptr: number): string;
  _cs_version(): number;
  _cs_describe_methods_json(): number;
  _cs_last_error(): number;
  _cs_plan_json(cfg: number): number;
  _cs_parse_scramble(text: number, out: number, outCap: number, err: number, errCap: number): number;
  _cs_parse_facelets(text: number, out: number, outCap: number, err: number, errCap: number): number;
  _cs_start(facelets: number, cfg: number): number;
  _cs_step(handle: number, budget: number): number;
  _cs_cancel(handle: number): void;
  _cs_free(handle: number): void;
  _cs_progress_json(handle: number): number;
  _cs_result_json(handle: number): number;
}

const ctx = self as unknown as DedicatedWorkerGlobalScope;
const BASE = import.meta.env.BASE_URL || '/cube-solver/';

let mod: WasmModule | null = null;
let faceletBuf = 0;
let errBuf = 0;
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

function configToText(c: Partial<SolveConfig>): string {
  const entries: [string, string][] = [
    ['method', c.method ?? 'cfop'],
    ['neutrality', c.neutrality ?? 'fixed'],
    ['searchDepth', c.searchDepth ?? 'normal'],
    ['rouxRightBlock', c.rouxRightBlock ? '1' : '0'],
    ['metric', (c.metric ?? 'HTM').toLowerCase()],
    ['optimalMode', c.optimalMode ?? 'fast'],
    ['llPlan', (c.llPlan ?? 'oll_pll').replace(/&/g, ' ')],
    ['ollLooks', String(c.ollLooks ?? 1)],
    ['pllLooks', String(c.pllLooks ?? 1)],
    ['customChain', (c.customChain ?? '').replace(/&/g, ' ')],
    ['zzCross', c.zzCross ? '1' : '0'],
    ['rouxEolr', c.rouxEolr ? '1' : '0'],
    ['stopAfter', (c.stopAfter ?? '').replace(/&/g, ' ')],
    ['singleStage', (c.singleStage ?? '').replace(/&/g, ' ')],
    ['bldM2Edges', c.bldM2Edges === false ? '0' : '1'],
    ['timeLimitMs', String(c.timeLimitMs ?? 0)],
    ['nodeLimit', String(c.nodeLimit ?? 0)],
  ];
  return entries.map(([k, v]) => `${k}=${v}`).join('&');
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

function startSolve(facelets: string, config: Partial<SolveConfig>): void {
  if (!mod) return;
  abortActiveSilently();
  const handle = withTwoStrings(facelets, configToText(config), (pf, pc) => mod!._cs_start(pf, pc));
  if (!handle) {
    const error = mod.UTF8ToString(mod._cs_last_error());
    post({ type: 'result', result: { ok: false, error, exitCode: 2 } as SolveResult });
    return;
  }
  activeHandle = handle;
  running = true;
  activeIsOptimal = config.method === 'optimal' || config.singleStage === 'optimal';
  lastProgressAt = 0;
  lastProgressKey = '';
  postProgress(true);
  sliceTimer = setTimeout(runSlice, 0);
}

function handleParse(kind: string, text: string): { ok: boolean; facelets?: string; error?: string } {
  if (!mod) return { ok: false, error: 'WASM module is not loaded' };
  const ok = withString(text, (ptr) => {
    if (kind === 'facelets') {
      return mod!._cs_parse_facelets(ptr, faceletBuf, 128, errBuf, 1024);
    }
    return mod!._cs_parse_scramble(ptr, faceletBuf, 128, errBuf, 1024);
  });
  if (!ok) return { ok: false, error: mod.UTF8ToString(errBuf) };
  return { ok: true, facelets: mod.UTF8ToString(faceletBuf) };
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
    faceletBuf = mod._malloc(128);
    errBuf = mod._malloc(1024);
    const version = mod.UTF8ToString(mod._cs_version());
    const methods = JSON.parse(mod.UTF8ToString(mod._cs_describe_methods_json())) as MethodsRegistry;
    post({ type: 'ready', version, methods });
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
    } else if (msg.type === 'solve') {
      post({ type: 'result', result: { ok: false, error: 'Engine is still loading' } });
    }
    return;
  }
  try {
    switch (msg.type) {
      case 'parse': {
        const res = handleParse(String(msg.kind ?? 'scramble'), String(msg.text ?? ''));
        post({ type: 'parsed', requestId: msg.requestId, ...res });
        break;
      }
      case 'plan': {
        const cfgText = configToText((msg.config ?? {}) as Partial<SolveConfig>);
        const plan = withString(cfgText, (ptr) => JSON.parse(mod!.UTF8ToString(mod!._cs_plan_json(ptr))) as PlanPreview);
        post({ type: 'plan', requestId: msg.requestId, plan });
        break;
      }
      case 'solve': {
        startSolve(String(msg.facelets ?? ''), (msg.config ?? {}) as Partial<SolveConfig>);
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
