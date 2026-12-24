import './style.css';
import { Cube3D } from './cube3d';
import {
  FACELET_DEFS,
  SOLVED_FACELETS,
  applyMove,
  applyNxnMove,
  nxnFaceletDefs,
  parseAlgString,
  parseNxnAlgString,
  setFaceletColor,
  solvedCubeState,
} from './cubeMoves';
import type { PuzzleView } from './puzzleView';
import { applySq1Token, parseSq1Alg, SOLVED_SQ1_STATE } from './sq1Moves';
import { Square1View } from './sq1View';
import { renderFailureResult, renderResult } from './results';
import type {
  MethodId,
  MethodsRegistry,
  Neutrality,
  PlanPreview,
  PlanStageInfo,
  ProgressEvent,
  PuzzleDescriptor,
  PuzzleMethodDescriptor,
  PuzzlesRegistry,
  RandomScrambleResponse,
  SolveConfig,
  SolveResult,
  SearchDepth,
} from './types';
import {
  byId,
  capitalize,
  clampPercent,
  copyWithFeedback,
  el,
  formatCompact,
  formatDuration,
  formatInt,
  formatSpeed,
} from './util';

// ---------------------------------------------------------------------------
// Method metadata

interface MethodMeta {
  name: string;
  tag: string;
  blurb: string;
  glyph: string;
  glyphBg: string;
  glyphFg: string;
}

const METHOD_ORDER: MethodId[] = ['optimal', 'cfop', 'roux', 'zz', 'petrus', 'bld'];

const METHOD_META: Record<MethodId, MethodMeta> = {
  optimal: {
    name: 'Optimal',
    tag: 'Two-phase · exact',
    blurb:
      'Kociemba two-phase solver. Fast returns the first solution; Proven optimal proves the shortest solution in HTM or QTM.',
    glyph: 'O',
    glyphBg: 'rgba(251, 191, 36, 0.18)',
    glyphFg: '#fde68a',
  },
  cfop: {
    name: 'CFOP',
    tag: 'Layers · full LL',
    blurb:
      'Cross, F2L and a deep choice of last-layer routes: OLL/PLL (1- or 2-look), COLL, OLLCP, ZBLS, ZBLL, WV, VHLS or a custom chain.',
    glyph: 'C',
    glyphBg: 'rgba(94, 234, 212, 0.17)',
    glyphFg: '#99f6e4',
  },
  roux: {
    name: 'Roux',
    tag: 'Blocks · <M,U> LSE',
    blurb:
      'First block, second block, CMLL and <M,U> LSE — split into 4a/4b/4c or combined into EOLR.',
    glyph: 'R',
    glyphBg: 'rgba(129, 140, 248, 0.2)',
    glyphFg: '#c7d2fe',
  },
  zz: {
    name: 'ZZ',
    tag: 'EO line · 1LLL subsets',
    blurb:
      'EOLine or EOCross into EO-preserving F2L with the same last-layer routes as CFOP.',
    glyph: 'Z',
    glyphBg: 'rgba(56, 189, 248, 0.18)',
    glyphFg: '#bae6fd',
  },
  petrus: {
    name: 'Petrus',
    tag: 'Blocks · EO · F2L',
    blurb:
      '2×2×2 block → 2×2×3 block → EO → F2L (with cross-edge conversion) and full last-layer options.',
    glyph: 'P',
    glyphBg: 'rgba(244, 114, 182, 0.18)',
    glyphFg: '#fbcfe8',
  },
  bld: {
    name: 'Blindfolded',
    tag: 'Old Pochmann / M2',
    blurb:
      'Old Pochmann or M2 edges + OP corners, Speffz letter memo and grouped execution.',
    glyph: 'B',
    glyphBg: 'rgba(167, 139, 250, 0.2)',
    glyphFg: '#ddd6fe',
  },
};

interface Sq1MethodMeta {
  tag: string;
  glyph: string;
  glyphBg: string;
  glyphFg: string;
}

const SQ1_METHOD_META: Record<string, Sq1MethodMeta> = {
  vandenbergh: {
    tag: 'Cubeshape · CO/EO · CP/EP',
    glyph: 'V',
    glyphBg: 'rgba(94, 234, 212, 0.17)',
    glyphFg: '#99f6e4',
  },
  lin: {
    tag: 'Cubeshape · OBL · PBL',
    glyph: 'L',
    glyphBg: 'rgba(129, 140, 248, 0.2)',
    glyphFg: '#c7d2fe',
  },
};

const SINGLE_STAGE_GROUPS: { label: string; ids: string[] }[] = [
  {
    label: 'CFOP · slots & last layer',
    ids: [
      'cross', 'f2l', 'f2l3', 'f2l_last', 'f2l_last_eo', 'eoll', 'ocll', 'oll',
      'cpll', 'epll', 'pll', 'coll', 'ollcp', 'zbls', 'vhls', 'wv', 'zbll',
    ],
  },
  { label: 'ZZ', ids: ['eoline', 'eocross', 'zzf2l'] },
  { label: 'Roux', ids: ['fb', 'sb', 'cmll', 'lse_eo', 'lse_ulur', 'lse_l4e'] },
  { label: 'Petrus', ids: ['p222', 'p223', 'petrus_eo', 'petrus_crossedge', 'petrus_f2l'] },
  { label: 'Standalone', ids: ['optimal', 'bld'] },
];

// ---------------------------------------------------------------------------
// Application state

type InputRowKind = 'solved' | 'scrambled' | 'custom' | 'invalid' | 'pending';
type Validity = { state: 'valid' } | { state: 'invalid'; error: string } | { state: 'pending' };

interface PlaybackStageRange {
  index: number;
  id: string;
  name: string;
  start: number;
  end: number;
}

interface ParseResponse {
  ok: boolean;
  state?: string;
  error?: string;
}

interface WorkerPlanMessage {
  type: 'plan';
  requestId: number;
  plan: PlanPreview;
}

interface InputRowInfo {
  text: string;
  kind: InputRowKind;
  meta: string;
}

interface PuzzleUiSnapshot {
  method: string;
  inputState: string;
  scrambleText: string;
  appliedScrambleText?: string;
  singleStage: string;
  stopAfter: string;
  inputRowInfo: InputRowInfo;
  validity: Validity;
  size?: number;
  parity: boolean;
}

const NXN_DEFAULT_SIZE = 5;
const BIG_CUBE_SIZES = [5, 6, 7, 8, 9, 10];
const MAX_WEB_CUBE_SIZE = 1000;

let view: PuzzleView;
let worker: Worker;

let engineReady = false;
let methodsRegistry: MethodsRegistry | null = null;
let puzzlesRegistry: PuzzlesRegistry | null = null;
let currentPuzzleId = '3x3';

const state = {
  method: 'cfop' as string,
  neutrality: 'fixed' as Neutrality,
  searchDepth: 'normal' as SearchDepth,
  rouxRightBlock: false,
  metric: 'HTM' as 'HTM' | 'QTM',
  optimalMode: 'fast' as 'fast' | 'optimal',
  llPlan: 'oll_pll',
  ollLooks: 1,
  pllLooks: 1,
  customChain: 'eoll, ocll, cpll, epll',
  zzCross: false,
  rouxEolr: false,
  stopAfter: '',
  singleStage: '',
  bldM2Edges: true,
  parity: true,
};

let nxnSize = NXN_DEFAULT_SIZE;

const puzzleUiSnapshots = new Map<string, PuzzleUiSnapshot>();

function defaultPuzzleSnapshot(puzzleId: string): PuzzleUiSnapshot {
  if (puzzleId === 'sq1') {
    return {
      method: 'vandenbergh',
      inputState: SOLVED_SQ1_STATE,
      scrambleText: '',
      appliedScrambleText: '',
      singleStage: '',
      stopAfter: '',
      inputRowInfo: { text: 'Solved Square-1 — ready as input', kind: 'solved', meta: '' },
      validity: { state: 'valid' },
      parity: true,
    };
  }
  const desc = puzzleDescriptor(puzzleId);
  if (puzzleId === '2x2' || puzzleId === '4x4' || puzzleId === 'nxn') {
    const size = puzzleId === 'nxn' ? NXN_DEFAULT_SIZE : desc?.fixedSize ?? (puzzleId === '2x2' ? 2 : 4);
    const method = desc?.methods.find((m) => m.implemented)?.id ?? desc?.methods[0]?.id ?? 'optimal';
    return {
      method,
      inputState: solvedCubeState(size),
      scrambleText: '',
      appliedScrambleText: '',
      singleStage: '',
      stopAfter: '',
      inputRowInfo: { text: 'Solved cube — ready as input', kind: 'solved', meta: '' },
      validity: { state: 'valid' },
      size,
      parity: true,
    };
  }
  return {
    method: 'cfop',
    inputState: SOLVED_FACELETS,
    scrambleText: '',
    appliedScrambleText: '',
    singleStage: '',
    stopAfter: '',
    inputRowInfo: { text: 'Solved cube — ready as input', kind: 'solved', meta: '' },
    validity: { state: 'valid' },
    parity: true,
  };
}

let inputState = SOLVED_FACELETS;
let currentState = SOLVED_FACELETS;
let inputValidity: Validity = { state: 'valid' };
let inputRowInfo: InputRowInfo = {
  text: 'Solved cube — ready as input',
  kind: 'solved',
  meta: '',
};
let paintModeActive = false;
let paintColor = 'U';
let paintValidationSeq = 0;

// Tracks the canonical scramble text that produced the current input state.
// Used to auto-apply an edited scramble when the user presses Solve directly.
let appliedScrambleText = '';
// Async input mutations (scramble/state parsing, random scrambles) must finish
// before a solve can start; otherwise Solve could race ahead and solve the old
// state (typically producing a confusing zero-move solution).
let inputEditEpoch = 0;
let pendingInputOps = 0;
let inputBusyLabel = '';
let solveQueuedAfterInput = false;
let playbackSpeedUserSet = false;

let planPreview: PlanPreview | null = null;
let planOk = false;
let planRequestSeq = 0;
let latestPlanRequestId = 0;

let solveInputState = SOLVED_FACELETS;
let solvePuzzleId = '3x3';
let solveSize = 3;
let isSolving = false;
let solveStartPerf = 0;
let elapsedTimerId: number | null = null;
let lastProgress: ProgressEvent | null = null;
let solvePlanStages: PlanStageInfo[] = [];
let solveIsOptimal = false;
let tablesKnownReady = false;

let currentResult: SolveResult | null = null;
let playbackMoves: string[] = [];
let playbackStageRanges: PlaybackStageRange[] = [];
let playbackPuzzleId = '3x3';
let playbackSize = 3;
let playbackIndex = 0;
let playbackPlaying = false;
let playbackRunToken = 0;

let parseSeq = 0;
const pendingParse = new Map<number, (res: ParseResponse) => void>();
let randomSeq = 0;
const pendingRandom = new Map<number, (res: RandomScrambleResponse) => void>();

// ---------------------------------------------------------------------------
// Puzzle registry helpers

function isThreeByThree(): boolean {
  return currentPuzzleId === '3x3';
}

function puzzleDescriptor(id: string): PuzzleDescriptor | null {
  return puzzlesRegistry?.puzzles.find((p) => p.id === id) ?? null;
}

function currentPuzzleDescriptor(): PuzzleDescriptor | null {
  return puzzleDescriptor(currentPuzzleId);
}

function currentMethodDescriptors(): PuzzleMethodDescriptor[] {
  const desc = currentPuzzleDescriptor();
  if (desc) return desc.methods;
  if (currentPuzzleId === '3x3') {
    return METHOD_ORDER.map((id) => ({
      id,
      name: METHOD_META[id].name,
      description: METHOD_META[id].blurb,
      aliases: [],
      beta: false,
      implemented: true,
      stages: [],
      stopAfter: [],
      options: [],
    }));
  }
  return [];
}

function currentMethodDescriptor(id = state.method): PuzzleMethodDescriptor | null {
  return currentMethodDescriptors().find((m) => m.id === id) ?? null;
}

function isCubeFamilyPuzzle(puzzleId = currentPuzzleId): boolean {
  return puzzleId === '2x2' || puzzleId === '4x4' || puzzleId === 'nxn';
}

function isCube3DPuzzle(puzzleId = currentPuzzleId): boolean {
  const desc = puzzleDescriptor(puzzleId);
  if (desc) return desc.implemented && (desc.renderer === 'cube3d' || puzzleId === '3x3');
  return puzzleId !== 'sq1';
}

function currentPuzzleSize(puzzleId = currentPuzzleId): number {
  if (puzzleId === 'nxn') return nxnSize;
  const desc = puzzleDescriptor(puzzleId);
  if (desc?.fixedSize) return desc.fixedSize;
  if (puzzleId === '3x3') return 3;
  return 0;
}

function cubeFaceletCount(puzzleId = currentPuzzleId, size?: number): number {
  if (puzzleId === 'sq1') return 25;
  const n = size ?? currentPuzzleSize(puzzleId);
  return n >= 2 ? 6 * n * n : 54;
}

function solvedStateForPuzzle(puzzleId = currentPuzzleId, sizeArg?: number): string {
  if (puzzleId === 'sq1') return SOLVED_SQ1_STATE;
  if (puzzleId === '3x3') return SOLVED_FACELETS;
  const size = sizeArg ?? currentPuzzleSize(puzzleId);
  return solvedCubeState(size >= 2 ? size : 3);
}

function solvedStatusText(puzzleId: string): string {
  return puzzleId === 'sq1' ? 'Solved Square-1 — ready as input' : 'Solved cube — ready as input';
}

function parsePuzzleAlg(puzzleId: string, alg: string): string[] {
  if (puzzleId === 'sq1') return parseSq1Alg(alg);
  if (isCubeFamilyPuzzle(puzzleId)) return parseNxnAlgString(alg);
  return parseAlgString(alg);
}

function applyPuzzleToken(puzzleId: string, stateText: string, token: string, sizeArg?: number): string {
  if (puzzleId === 'sq1') return applySq1Token(stateText, token);
  if (isCubeFamilyPuzzle(puzzleId)) {
    return applyNxnMove(stateText, token, sizeArg ?? currentPuzzleSize(puzzleId));
  }
  return applyMove(stateText, token);
}

function puzzleTokenCount(puzzleId: string, text: string): number {
  if (!text.trim()) return 0;
  if (puzzleId === 'sq1') {
    try {
      return parseSq1Alg(text).length;
    } catch {
      return 0;
    }
  }
  if (isCubeFamilyPuzzle(puzzleId)) {
    try {
      return parseNxnAlgString(text).length;
    } catch {
      return 0;
    }
  }
  return text.trim().split(/\s+/).filter(Boolean).length;
}

function puzzleContextMatches(puzzleId: string, size: number): boolean {
  if (currentPuzzleId !== puzzleId) return false;
  if (puzzleId === 'nxn' && nxnSize !== size) return false;
  return true;
}

// ---------------------------------------------------------------------------
// Config helpers

function getConfig(): SolveConfig {
  return {
    puzzle: currentPuzzleId,
    method: state.method,
    neutrality: state.neutrality,
    searchDepth: state.searchDepth,
    rouxRightBlock: state.rouxRightBlock,
    metric: state.metric,
    optimalMode: state.optimalMode,
    llPlan: state.llPlan,
    ollLooks: state.ollLooks,
    pllLooks: state.pllLooks,
    customChain: state.customChain,
    zzCross: state.zzCross,
    rouxEolr: state.rouxEolr,
    stopAfter: state.singleStage ? '' : state.stopAfter,
    singleStage: state.singleStage,
    bldM2Edges: state.bldM2Edges,
    parity: state.parity,
    size: currentPuzzleId === 'nxn' ? nxnSize : undefined,
    timeLimitMs: 0,
    nodeLimit: 0,
  };
}

function stageNameForId(id?: string): string {
  if (!id) return '';
  const planStage = planPreview?.stages?.find((s) => s.id === id);
  if (planStage) return planStage.name;
  const choice = planPreview?.stopChoices?.find((s) => s.id === id);
  if (choice) return choice.name;
  const single = methodsRegistry?.singleStages.find((s) => s.id === id);
  if (single) return single.name;
  for (const md of currentMethodDescriptors()) {
    const stage = md.stages.find((s) => s.id === id);
    if (stage) return stage.name;
  }
  return id;
}

function methodNameForId(id?: string): string {
  if (!id) return 'Solver';
  if (isThreeByThree() && id in METHOD_META) return METHOD_META[id as MethodId].name;
  const md = currentMethodDescriptors().find((m) => m.id === id);
  if (md) return md.name;
  if (id in METHOD_META) return METHOD_META[id as MethodId].name;
  return capitalize(id);
}

// ---------------------------------------------------------------------------
// Worker protocol

function parseWithWorker(
  kind: 'scramble' | 'facelets',
  text: string,
  puzzle = currentPuzzleId,
  size = currentPuzzleSize(puzzle),
): Promise<ParseResponse> {
  return new Promise((resolve) => {
    if (!engineReady || !worker) {
      resolve({ ok: false, error: 'Engine is still loading' });
      return;
    }
    const requestId = ++parseSeq;
    pendingParse.set(requestId, resolve);
    worker.postMessage({ type: 'parse', requestId, kind, text, puzzle, size });
  });
}

function randomScrambleWithWorker(
  puzzle = currentPuzzleId,
  size = currentPuzzleSize(puzzle),
): Promise<RandomScrambleResponse> {
  return new Promise((resolve) => {
    if (!engineReady || !worker) {
      resolve({ ok: false, error: 'Engine is still loading' });
      return;
    }
    const requestId = ++randomSeq;
    pendingRandom.set(requestId, resolve);
    worker.postMessage({ type: 'random', requestId, puzzle, length: 0, size });
  });
}

function requestPlan(): void {
  if (!engineReady || !worker) return;
  const requestId = ++planRequestSeq;
  latestPlanRequestId = requestId;
  worker.postMessage({ type: 'plan', requestId, config: getConfig() });
}

function handleWorkerMessage(ev: MessageEvent): void {
  const msg = ev.data as Record<string, unknown>;
  switch (msg.type) {
    case 'ready':
      onEngineReady(
        String(msg.version ?? '?'),
        msg.methods as MethodsRegistry,
        msg.puzzles as PuzzlesRegistry,
      );
      break;
    case 'init-error':
      onEngineError(String(msg.error ?? 'Engine failed to load'));
      break;
    case 'parsed': {
      const id = Number(msg.requestId);
      const cb = pendingParse.get(id);
      pendingParse.delete(id);
      cb?.({
        ok: Boolean(msg.ok),
        state: typeof msg.state === 'string' ? msg.state : undefined,
        error: typeof msg.error === 'string' ? msg.error : undefined,
      });
      break;
    }
    case 'random': {
      const id = Number(msg.requestId);
      const cb = pendingRandom.get(id);
      pendingRandom.delete(id);
      cb?.({
        ok: Boolean(msg.ok),
        scramble: typeof msg.scramble === 'string' ? msg.scramble : undefined,
        state: typeof msg.state === 'string' ? msg.state : undefined,
        error: typeof msg.error === 'string' ? msg.error : undefined,
      });
      break;
    }
    case 'plan':
      onPlanReply((msg as unknown as WorkerPlanMessage).requestId, (msg as unknown as WorkerPlanMessage).plan);
      break;
    case 'progress':
      onProgressMessage(msg.progress as ProgressEvent);
      break;
    case 'result':
      onSolveResult(msg.result as SolveResult);
      break;
    case 'error': {
      const error = String(msg.error ?? 'Unknown engine error');
      console.error('Cube engine error:', error);
      if (isSolving) onSolveResult({ ok: false, error });
      break;
    }
    default:
      break;
  }
}

function onEngineReady(
  version: string,
  registry: MethodsRegistry,
  puzzles: PuzzlesRegistry,
): void {
  engineReady = true;
  methodsRegistry = registry;
  puzzlesRegistry = puzzles;
  const pill = byId<HTMLSpanElement>('engineStatus');
  pill.classList.remove('loading', 'error');
  pill.classList.add('ready');
  byId<HTMLSpanElement>('engineStatusText').textContent = `Engine ready · v${version}`;
  populatePuzzleSelect();
  applyPuzzleChrome();
  renderMethodTabs();
  populateSingleStageSelect();
  syncOptionVisibility();
  updateMethodBlurb();
  updateSolveButton();
  requestPlan();
}

function onEngineError(message: string): void {
  engineReady = false;
  const pill = byId<HTMLSpanElement>('engineStatus');
  pill.classList.remove('loading', 'ready');
  pill.classList.add('error');
  byId<HTMLSpanElement>('engineStatusText').textContent = 'Engine failed to load';
  planOk = false;
  pendingParse.forEach((cb) => cb({ ok: false, error: message }));
  pendingParse.clear();
  pendingRandom.forEach((cb) => cb({ ok: false, error: message }));
  pendingRandom.clear();
  const planError = byId<HTMLParagraphElement>('planError');
  planError.textContent = `Could not load the WebAssembly engine: ${message}`;
  planError.classList.remove('hidden');
  byId<HTMLSpanElement>('planMeta').textContent = 'Unavailable';
  byId<HTMLSpanElement>('progressStageName').textContent = 'Engine unavailable';
  byId<HTMLSpanElement>('progressMessage').textContent = message;
  updateSolveButton();
  console.error('Cube engine failed to initialise:', message);
}

function onPlanReply(requestId: number, plan: PlanPreview): void {
  if (requestId !== latestPlanRequestId) return;

  if (!plan.ok && state.stopAfter && state.singleStage === '') {
    state.stopAfter = '';
    requestPlan();
    return;
  }
  if (plan.ok && state.singleStage === '') {
    const ids = (plan.stopChoices ?? []).map((c) => c.id);
    if (state.stopAfter && !ids.includes(state.stopAfter)) {
      state.stopAfter = '';
      requestPlan();
      return;
    }
  }

  planPreview = plan;
  planOk = Boolean(plan.ok);
  renderPlanPreview();
  syncStopSelect();
  updateSolveButton();

  if (!isSolving) {
    resetProgressIdle(
      planOk ? 'Ready — configure a method and press Solve.' : 'Fix the configuration to continue.',
    );
  }
}

// ---------------------------------------------------------------------------
// Puzzle selection and per-puzzle views

function puzzleSelectValueForCurrent(): string {
  if (currentPuzzleId === 'nxn') {
    const select = byId<HTMLSelectElement>('puzzleSelect');
    const preset = `nxn:${nxnSize}`;
    if (Array.from(select.options).some((o) => o.value === preset)) return preset;
  }
  return currentPuzzleId;
}

function syncPuzzleSelectValue(): void {
  const select = byId<HTMLSelectElement>('puzzleSelect');
  if (!select.options.length) return;
  const preferred = puzzleSelectValueForCurrent();
  const values = Array.from(select.options).map((o) => o.value);
  select.value = values.includes(preferred) ? preferred : currentPuzzleId;
}

function parsePuzzleSelectValue(value: string): { puzzleId: string; size?: number } {
  const match = /^nxn:(\d+)$/.exec(value);
  if (match) return { puzzleId: 'nxn', size: Number(match[1]) };
  return { puzzleId: value };
}

function populatePuzzleSelect(): void {
  const select = byId<HTMLSelectElement>('puzzleSelect');
  select.innerHTML = '';
  if (!puzzlesRegistry) {
    const opt = el('option');
    opt.value = '3x3';
    opt.textContent = '3x3x3';
    select.appendChild(opt);
    select.disabled = true;
    return;
  }
  for (const p of puzzlesRegistry.puzzles) {
    const opt = el('option');
    opt.value = p.id;
    const methods = p.methods.map((m) => (m.beta ? `${m.name} (beta)` : m.name)).join(', ');
    if (p.implemented) {
      opt.textContent = p.name;
      opt.title = `${p.name} · implemented`;
    } else {
      const status = capitalize(p.status);
      opt.textContent = `${p.name} — ${status}${methods ? ` · ${methods}` : ''}`;
      opt.title = `${p.name} · ${status}${methods ? `: ${methods}` : ''}`;
    }
    opt.disabled = !p.implemented;
    opt.dataset.status = p.status;
    select.appendChild(opt);
    if (p.id === 'nxn') {
      opt.title = 'NxNxN — arbitrary big cube size (choose custom size below)';
      for (const size of BIG_CUBE_SIZES) {
        const preset = el('option');
        preset.value = `nxn:${size}`;
        preset.textContent = `${size}×${size}×${size}`;
        preset.title = `${size}×${size}×${size} big cube · implemented`;
        preset.disabled = false;
        preset.dataset.status = p.status;
        preset.dataset.basePuzzle = 'nxn';
        preset.dataset.cubeSize = String(size);
        select.appendChild(preset);
      }
    }
  }
  if (!puzzlesRegistry.puzzles.some((p) => p.id === currentPuzzleId && p.implemented)) {
    const first = puzzlesRegistry.puzzles.find((p) => p.implemented);
    if (first) currentPuzzleId = first.id;
  }
  syncPuzzleSelectValue();
  select.disabled = false;
}

function applyPuzzleChrome(): void {
  const desc = currentPuzzleDescriptor();
  const is3 = isThreeByThree();
  const isSq1 = currentPuzzleId === 'sq1';
  const cubeFamily = isCubeFamilyPuzzle();
  const size = currentPuzzleSize();
  const facelets = cubeFaceletCount();
  byId<HTMLHeadingElement>('cubeHeading').textContent = isSq1
    ? 'Interactive Square-1'
    : is3
      ? 'Interactive cube'
      : `Interactive ${desc?.name ?? 'cube'}`;
  byId<HTMLSpanElement>('stateInputLabel').textContent = is3
    ? 'Facelet input'
    : isSq1
      ? 'State input'
      : 'Facelet / state input';
  byId<HTMLSpanElement>('stateInputHint').textContent = is3
    ? '54 characters · secondary input'
    : isSq1
      ? '25 characters · canonical state'
      : `${facelets} characters · canonical state`;
  byId<HTMLButtonElement>('applyFaceletBtn').textContent = is3 ? 'Apply facelets' : 'Apply state';
  const ta = byId<HTMLTextAreaElement>('faceletInput');
  ta.setAttribute('aria-label', is3 ? 'Facelet string' : 'Canonical state string');
  byId<HTMLParagraphElement>('stateInputHelp').textContent = is3
    ? 'Order: 9 stickers each of U, R, F, D, L, B (row-major from the standard net). Centre stickers stay fixed.'
    : isSq1
      ? '24 lowercase hex slot digits (top 0–11, bottom 12–23) followed by slice bit 1 (solved slice) or 0 (flipped). Scramble or canonical state input is accepted.'
      : cubeFamily
        ? `Canonical state: ${facelets} stickers in URFDLB order — ${size}×${size} stickers per face, row-major. Wide and inner-slice notation (Rw, 2R, 3-4Rw) is accepted in the scramble field.`
        : desc?.stateFormat ?? 'Canonical state input.';
  const scramble = byId<HTMLInputElement>('scrambleInput');
  scramble.placeholder = isSq1
    ? 'e.g. (-2,-1)/(3,0)/(-4,-3)/'
    : is3
      ? "e.g. R U R' U' F2 L D B' R2 U2"
      : cubeFamily
        ? size === 2
          ? "e.g. R U R' U' F2 L D B'"
          : "e.g. R U Rw' 2R F2"
        : desc?.notation ?? 'Scramble';
  scramble.setAttribute('aria-label', is3 ? '3x3x3 scramble' : 'Puzzle scramble or state');
  const paintBtn = byId<HTMLButtonElement>('paintToggleBtn');
  const canPaint = is3 || (cubeFamily && Boolean(desc?.implemented));
  paintBtn.classList.toggle('hidden', !canPaint);
  byId<HTMLDivElement>('paintPalette').classList.toggle('hidden', !canPaint || !paintModeActive);
  byId<HTMLDivElement>('paintHint').classList.toggle('hidden', !canPaint || !paintModeActive);
  byId<HTMLButtonElement>('randomScrambleBtn').title = isSq1
    ? 'Generate a random Square-1 scramble'
    : is3
      ? 'Generate a random 3x3 scramble'
      : cubeFamily
        ? `Generate a random ${size}x${size}x${size} scramble`
        : 'Generate a random scramble';
  byId<HTMLElement>('resultEmptyTitle').textContent = is3
    ? 'Your verified 3×3×3 solution will appear here.'
    : `Your verified ${desc?.name ?? 'puzzle'} solution will appear here.`;
  const emptyCopy = document.getElementById('resultEmptyCopy');
  if (emptyCopy) {
    emptyCopy.textContent = is3
      ? 'Every stage is checked against physical cube state before a solution is reported. Stage cards include algorithms, case names, fallbacks and playback.'
      : 'Every stage is checked against the puzzle state before a solution is reported. Stage cards include algorithms, case names, fallbacks and playback.';
  }

  const badge = byId<HTMLSpanElement>('puzzleStatusBadge');
  const meta = byId<HTMLSpanElement>('puzzleMeta');
  const planned = byId<HTMLParagraphElement>('puzzlePlanned');
  if (desc) {
    badge.textContent = desc.implemented ? 'Implemented' : 'Planned';
    badge.className = 'mode-badge' + (desc.implemented ? '' : ' planned');
    meta.textContent = `${desc.notation} · ${desc.stateFormat}`;
    if (!desc.implemented) {
      const methodNames = desc.methods
        .map((m) => (m.beta ? `${m.name} (beta)` : m.name))
        .join(', ');
      planned.textContent = `${desc.name} is ${desc.status} in the puzzle registry${
        methodNames ? ` (${methodNames})` : ''
      }. The solver and 3D view are not implemented yet.`;
      planned.classList.remove('hidden');
    } else {
      planned.textContent = '';
      planned.classList.add('hidden');
    }
  } else {
    badge.textContent = 'Implemented';
    badge.className = 'mode-badge';
    meta.textContent = 'Registry loading…';
    planned.textContent = '';
    planned.classList.add('hidden');
  }

  const sizeField = byId<HTMLDivElement>('sizeField');
  const showSize = Boolean(desc?.arbitrarySize);
  sizeField.classList.toggle('hidden', !showSize);
  if (showSize) {
    const sizeInput = byId<HTMLInputElement>('cubeSizeInput');
    if (document.activeElement !== sizeInput || isSolving) sizeInput.value = String(nxnSize);
    sizeInput.disabled = isSolving;
    byId<HTMLSpanElement>('sizeError').classList.add('hidden');
  } else {
    byId<HTMLSpanElement>('sizeError').classList.add('hidden');
  }
  syncCubeSizePresetButtons();
  syncPuzzleSelectValue();
}

function syncCubeSizePresetButtons(): void {
  document.querySelectorAll<HTMLButtonElement>('#bigCubePresets [data-cube-size]').forEach((btn) => {
    const size = Number(btn.dataset.cubeSize);
    const active = currentPuzzleId === 'nxn' && size === nxnSize;
    btn.classList.toggle('active', active);
    btn.setAttribute('aria-pressed', String(active));
    btn.disabled = isSolving;
  });
}
function saveCurrentPuzzleUi(): void {
  const pending = inputValidity.state === 'pending';
  puzzleUiSnapshots.set(currentPuzzleId, {
    method: state.method,
    inputState,
    scrambleText: byId<HTMLInputElement>('scrambleInput').value,
    appliedScrambleText,
    singleStage: state.singleStage,
    stopAfter: state.stopAfter,
    inputRowInfo: pending
      ? { text: 'Painted state — valid cube', kind: 'custom', meta: 'painted' }
      : { ...inputRowInfo },
    validity: pending ? { state: 'valid' } : inputValidity,
    size: currentPuzzleId === 'nxn' ? nxnSize : undefined,
    parity: state.parity,
  });
}

function onPuzzleSelectChange(): void {
  const select = byId<HTMLSelectElement>('puzzleSelect');
  const choice = parsePuzzleSelectValue(select.value);
  if (isSolving) {
    syncPuzzleSelectValue();
    return;
  }
  const next = choice.puzzleId;
  if (next === currentPuzzleId) {
    if (next === 'nxn' && choice.size !== undefined && choice.size !== nxnSize) {
      if (choice.size >= 2 && choice.size <= MAX_WEB_CUBE_SIZE) applyNxnSize(choice.size);
      else syncPuzzleSelectValue();
    } else {
      syncPuzzleSelectValue();
    }
    return;
  }
  const desc = puzzleDescriptor(next);
  if (!desc || !desc.implemented) {
    syncPuzzleSelectValue();
    return;
  }
  switchPuzzle(next);
  if (next === 'nxn' && choice.size !== undefined && choice.size !== nxnSize) {
    if (choice.size >= 2 && choice.size <= MAX_WEB_CUBE_SIZE) applyNxnSize(choice.size);
    else syncPuzzleSelectValue();
  } else {
    syncPuzzleSelectValue();
  }
}

function createViewForPuzzle(puzzleId: string, container: HTMLElement): PuzzleView {
  if (puzzleId === 'sq1') return new Square1View(container);
  const size =
    puzzleId === 'nxn'
      ? nxnSize
      : puzzleDescriptor(puzzleId)?.fixedSize ?? (puzzleId === '3x3' ? 3 : 3);
  return new Cube3D(
    container,
    {
      onStickerClick: (index) => handleStickerPaint(index),
    },
    size,
  );
}

function switchPuzzle(puzzleId: string): void {
  if (isSolving || puzzleId === currentPuzzleId) return;
  solveQueuedAfterInput = false;
  saveCurrentPuzzleUi();
  resetPlaybackToNone();
  clearResultArea();
  paintValidationSeq++;
  planPreview = null;
  planOk = false;
  if (!puzzleUiSnapshots.has(puzzleId)) {
    puzzleUiSnapshots.set(puzzleId, defaultPuzzleSnapshot(puzzleId));
  }
  const snapshot = puzzleUiSnapshots.get(puzzleId)!;
  currentPuzzleId = puzzleId;
  if (puzzleId === 'nxn') nxnSize = snapshot.size ?? NXN_DEFAULT_SIZE;
  state.method = snapshot.method;
  state.singleStage = snapshot.singleStage;
  state.stopAfter = snapshot.stopAfter;
  state.parity = snapshot.parity ?? true;
  paintModeActive = false;
  byId<HTMLButtonElement>('paintToggleBtn').setAttribute('aria-pressed', 'false');

  view.dispose();
  const viewport = byId<HTMLDivElement>('cubeViewport');
  viewport.replaceChildren();
  view = createViewForPuzzle(puzzleId, viewport);
  view.setPaintColor(paintColor);
  view.setPaintMode(false);

  inputEditEpoch++;
  inputState = snapshot.inputState;
  currentState = inputState;
  inputRowInfo = { ...snapshot.inputRowInfo };
  inputValidity = snapshot.validity;
  appliedScrambleText = snapshot.appliedScrambleText ?? '';
  view.setState(inputState);
  byId<HTMLTextAreaElement>('faceletInput').value = inputState;
  byId<HTMLInputElement>('scrambleInput').value = snapshot.scrambleText;
  byId<HTMLSpanElement>('faceletError').textContent = '';
  hideScrambleError();
  applyInputStateRow();
  syncPuzzleSelectValue();
  applyPuzzleChrome();
  renderMethodTabs();
  populateSingleStageSelect();
  syncStopSelect();
  syncOptionVisibility();
  updateMethodBlurb();
  renderPlanPreview();
  resetProgressIdle('Puzzle changed — solve again.');
  updateSolveButton();
  updateCubeModeBadge();
  requestPlan();
}

// ---------------------------------------------------------------------------
// Method tabs and options visibility

function renderMethodTabs(): void {
  const container = byId<HTMLDivElement>('methodTabs');
  container.innerHTML = '';
  const desc = currentPuzzleDescriptor();
  const methods = currentMethodDescriptors();
  if (methods.length === 0) return;
  if (!methods.some((m) => m.id === state.method)) {
    const first = methods.find((m) => m.implemented) ?? methods[0];
    state.method = first.id;
  }
  container.dataset.count = String(methods.length);
  const is3 = isThreeByThree();
  for (const md of methods) {
    const meta3 = is3 ? METHOD_META[md.id as MethodId] : undefined;
    const metaSq = !is3 ? SQ1_METHOD_META[md.id] : undefined;
    const btn = el('button', 'method-tab' + (state.method === md.id ? ' active' : ''));
    btn.type = 'button';
    btn.dataset.method = md.id;
    btn.dataset.beta = md.beta ? 'true' : 'false';
    btn.setAttribute('role', 'tab');
    btn.setAttribute('aria-selected', String(state.method === md.id));
    btn.disabled = !md.implemented || (desc ? !desc.implemented : false);
    btn.style.setProperty('--glyph-bg', meta3?.glyphBg ?? metaSq?.glyphBg ?? 'rgba(148, 163, 184, 0.16)');
    btn.style.setProperty('--glyph-fg', meta3?.glyphFg ?? metaSq?.glyphFg ?? '#e2e8f0');
    const nameRow = el('span', 'method-name-row');
    nameRow.appendChild(el('span', 'method-name', md.name));
    if (md.beta) {
      const beta = el('span', 'beta-badge method-beta', 'BETA');
      beta.title = 'Beta method — full soak coverage pending';
      nameRow.appendChild(beta);
    }
    const glyphText =
      meta3?.glyph ?? metaSq?.glyph ?? (md.name.trim()[0] ?? '?').toUpperCase();
    const glyph = el('span', 'method-glyph', glyphText);
    glyph.setAttribute('aria-hidden', 'true');
    const tagText = (meta3?.tag ?? metaSq?.tag ?? md.stages.map((s) => s.name).join(' · ')) || md.description;
    btn.append(nameRow, el('span', 'method-tag', tagText), glyph);
    btn.addEventListener('click', () => selectMethod(md.id));
    container.appendChild(btn);
  }
}

function updateMethodBlurb(): void {
  const md = currentMethodDescriptor();
  const blurb =
    isThreeByThree() && state.method in METHOD_META
      ? METHOD_META[state.method as MethodId].blurb
      : md?.description ?? 'Pick a solving method and tune every stage.';
  byId<HTMLSpanElement>('methodBlurb').textContent = blurb;
}

function selectMethod(id: string): void {
  if (isSolving) return;
  const md = currentMethodDescriptor(id);
  if (md && !md.implemented) return;
  const desc = currentPuzzleDescriptor();
  if (desc && !desc.implemented) return;
  state.method = id;
  state.stopAfter = '';
  state.singleStage = '';
  byId<HTMLSelectElement>('stopAfterSelect').value = '';
  byId<HTMLSelectElement>('singleStageSelect').value = '';
  document.querySelectorAll<HTMLButtonElement>('.method-tab').forEach((btn) => {
    const active = btn.dataset.method === id;
    btn.classList.toggle('active', active);
    btn.setAttribute('aria-selected', String(active));
  });
  if (!isThreeByThree()) populateSingleStageSelect();
  onConfigChanged();
}

function syncCubeOptionControls(): void {
  const useQtm = state.metric === 'QTM';
  document.querySelectorAll<HTMLButtonElement>('#cubeMetricGroup [data-cube-metric]').forEach((btn) => {
    const active = (btn.dataset.cubeMetric === 'QTM') === useQtm;
    btn.classList.toggle('active', active);
    btn.setAttribute('aria-pressed', String(active));
  });
  const useOptimal = state.optimalMode === 'optimal';
  document.querySelectorAll<HTMLButtonElement>('#cubeOptimalModeGroup [data-cube-optimal-mode]').forEach((btn) => {
    const active = (btn.dataset.cubeOptimalMode === 'optimal') === useOptimal;
    btn.classList.toggle('active', active);
    btn.setAttribute('aria-pressed', String(active));
  });
  const parity = document.getElementById('cubeParityToggle') as HTMLInputElement | null;
  if (parity) parity.checked = state.parity;
  const llInput = document.getElementById('cubeLlPlanInput') as HTMLInputElement | null;
  if (llInput && document.activeElement !== llInput) llInput.value = state.llPlan;
  setSegmented('#optimalModeGroup [data-optimal-mode]', 'optimalMode', state.optimalMode);
  setSegmented('#metricGroup [data-metric]', 'metric', state.metric);
}

function syncOptionVisibility(): void {
  const is3 = isThreeByThree();
  byId<HTMLDivElement>('optionsArea').hidden = !is3;
  document.querySelectorAll<HTMLElement>('#optionsArea [data-method]').forEach((node) => {
    const methods = (node.dataset.method ?? '').split(/\s+/);
    node.hidden = !is3 || !methods.includes(state.method);
  });
  const showLL = is3 && ['cfop', 'zz', 'petrus'].includes(state.method);
  byId<HTMLDivElement>('optOllLooks').hidden = !(showLL && state.llPlan === 'oll_pll');
  byId<HTMLDivElement>('optPllLooks').hidden = !(showLL && state.llPlan === 'oll_pll');
  byId<HTMLDivElement>('optCustomChain').hidden = !(showLL && state.llPlan === 'custom');

  const desc = currentPuzzleDescriptor();
  const cubeFamily = !is3 && Boolean(desc?.implemented) && desc?.renderer === 'cube3d';
  const opts = new Set(currentMethodDescriptor()?.options ?? []);
  const showParity = cubeFamily && opts.has('parity');
  const showMetric = cubeFamily && opts.has('metric');
  const showOptimal = cubeFamily && opts.has('optimalMode');
  const showLlPlan = cubeFamily && opts.has('llPlan');
  byId<HTMLDivElement>('optCubeParity').hidden = !showParity;
  byId<HTMLDivElement>('optCubeMetric').hidden = !showMetric;
  byId<HTMLDivElement>('optCubeOptimalMode').hidden = !showOptimal;
  byId<HTMLDivElement>('optCubeLlPlan').hidden = !showLlPlan;
  byId<HTMLDivElement>('cubeOptionsArea').hidden = !(showParity || showMetric || showOptimal || showLlPlan);
  syncCubeOptionControls();
}

function onConfigChanged(): void {
  syncOptionVisibility();
  updateMethodBlurb();
  if (!isSolving) clearStaleSolveOutput();
  requestPlan();
}

function populateSingleStageSelect(): void {
  const sel = byId<HTMLSelectElement>('singleStageSelect');
  sel.innerHTML = '';
  const none = el('option');
  none.value = '';
  none.textContent = 'None — run the method plan';
  sel.appendChild(none);
  if (!isThreeByThree()) {
    const md = currentMethodDescriptor();
    const desc = currentPuzzleDescriptor();
    if (!md || !desc || !desc.implemented || !md.implemented) {
      sel.disabled = true;
      return;
    }
    for (const st of md.stages) {
      const opt = el('option');
      opt.value = st.id;
      opt.textContent = st.name;
      sel.appendChild(opt);
    }
    sel.disabled = false;
    sel.value = state.singleStage;
    return;
  }
  if (!methodsRegistry) {
    sel.disabled = true;
    return;
  }
  const nameMap = new Map(methodsRegistry.singleStages.map((s) => [s.id, s.name]));
  const used = new Set<string>();
  for (const group of SINGLE_STAGE_GROUPS) {
    const ids = group.ids.filter((id) => nameMap.has(id));
    if (ids.length === 0) continue;
    const og = document.createElement('optgroup');
    og.label = group.label;
    for (const id of ids) {
      used.add(id);
      const opt = el('option');
      opt.value = id;
      opt.textContent = nameMap.get(id) ?? id;
      og.appendChild(opt);
    }
    sel.appendChild(og);
  }
  const rest = methodsRegistry.singleStages.filter((s) => !used.has(s.id));
  if (rest.length > 0) {
    const og = document.createElement('optgroup');
    og.label = 'More';
    for (const s of rest) {
      const opt = el('option');
      opt.value = s.id;
      opt.textContent = s.name;
      og.appendChild(opt);
    }
    sel.appendChild(og);
  }
  sel.disabled = false;
  sel.value = state.singleStage;
}

// ---------------------------------------------------------------------------
// Plan preview, stop-after select and solve-button state

function renderPlanPreview(): void {
  const stagesEl = byId<HTMLDivElement>('planStages');
  const errorEl = byId<HTMLParagraphElement>('planError');
  const hintEl = byId<HTMLParagraphElement>('planHint');
  const metaEl = byId<HTMLSpanElement>('planMeta');
  stagesEl.innerHTML = '';
  metaEl.classList.remove('warn');
  if (!planPreview) {
    metaEl.textContent = 'Loading…';
    errorEl.classList.add('hidden');
    hintEl.classList.add('hidden');
    return;
  }
  if (!planPreview.ok) {
    metaEl.textContent = 'Invalid configuration';
    metaEl.classList.add('warn');
    errorEl.textContent = planPreview.error ?? 'Invalid configuration';
    errorEl.classList.remove('hidden');
    hintEl.classList.add('hidden');
    return;
  }
  errorEl.classList.add('hidden');
  errorEl.textContent = '';
  const stages = planPreview.stages ?? [];
  stages.forEach((st, i) => {
    if (i > 0) stagesEl.appendChild(el('span', 'plan-arrow', '→'));
    const chip = el('span', 'plan-step');
    chip.title = st.id;
    chip.appendChild(el('span', 'plan-step-index', String(i + 1)));
    chip.appendChild(el('span', 'plan-step-name', st.name));
    stagesEl.appendChild(chip);
  });
  if (planPreview.singleStage) {
    metaEl.textContent = 'Single stage';
    hintEl.textContent =
      'Single-stage mode checks preconditions when solving starts and stops after the selected stage.';
    hintEl.classList.remove('hidden');
  } else if (planPreview.truncated) {
    const stopId = planPreview.requestedStop || state.stopAfter;
    const stopName =
      (planPreview.stopChoices ?? []).find((c) => c.id === stopId)?.name ?? stageNameForId(stopId);
    metaEl.textContent = `Stopped after ${stopName || 'requested stage'}`;
    metaEl.classList.add('warn');
    hintEl.classList.add('hidden');
  } else {
    metaEl.textContent = `${stages.length} stage${stages.length === 1 ? '' : 's'}`;
    hintEl.classList.add('hidden');
  }
}

function syncStopSelect(): void {
  const select = byId<HTMLSelectElement>('stopAfterSelect');
  const choices = planPreview?.ok ? planPreview.stopChoices ?? [] : [];
  const signature = JSON.stringify(choices);
  if (select.dataset.sig !== signature) {
    select.innerHTML = '';
    const full = el('option');
    full.value = '';
    full.textContent = 'Solve full plan';
    select.appendChild(full);
    for (const c of choices) {
      const opt = el('option');
      opt.value = c.id;
      opt.textContent = c.name;
      select.appendChild(opt);
    }
    select.dataset.sig = signature;
  }
  select.value = choices.some((c) => c.id === state.stopAfter) ? state.stopAfter : '';
  select.disabled = Boolean(state.singleStage);
}

function beginInputOp(label: string): number {
  pendingInputOps++;
  inputBusyLabel = label;
  updateSolveButton();
  return ++inputEditEpoch;
}

function flushQueuedSolve(): void {
  if (!solveQueuedAfterInput) return;
  if (isSolving || pendingInputOps > 0 || inputValidity.state === 'pending') return;
  solveQueuedAfterInput = false;
  if (inputValidity.state === 'valid' && engineReady && planOk) void requestSolve();
}

function endInputOp(): void {
  pendingInputOps = Math.max(0, pendingInputOps - 1);
  if (pendingInputOps === 0) inputBusyLabel = '';
  updateSolveButton();
  flushQueuedSolve();
}

function inputOpIsCurrent(opId: number, puzzleId: string, size: number): boolean {
  return opId === inputEditEpoch && puzzleContextMatches(puzzleId, size);
}

function updateSolveButton(): void {
  const btn = byId<HTMLButtonElement>('solveBtn');
  const label = byId<HTMLSpanElement>('solveBtnLabel');
  const busy = pendingInputOps > 0 || inputValidity.state === 'pending';
  // Keep Solve clickable while an input operation is in flight so a click can
  // queue a solve for immediately after the scramble/state finishes applying.
  const canSolve =
    engineReady && planOk && !isSolving && (busy || inputValidity.state === 'valid');
  btn.disabled = !canSolve;
  btn.setAttribute('aria-busy', String(busy || isSolving));
  btn.title = busy ? 'Solve will start after the current input operation finishes' : '';
  const failed = byId<HTMLSpanElement>('engineStatus').classList.contains('error');
  const desc = currentPuzzleDescriptor();
  const puzzleName = desc?.name ?? 'puzzle';
  if (failed) label.textContent = 'Engine unavailable';
  else if (isSolving) label.textContent = 'Solving…';
  else if (!engineReady) label.textContent = 'Loading engine…';
  else if (pendingInputOps > 0) label.textContent = inputBusyLabel || 'Updating state…';
  else if (inputValidity.state === 'pending') label.textContent = 'Validating state…';
  else if (inputValidity.state === 'invalid') {
    label.textContent = isThreeByThree() ? 'Invalid cube state' : 'Invalid puzzle state';
  } else if (!planOk) label.textContent = 'Fix configuration';
  else label.textContent = isThreeByThree() ? 'Solve cube' : `Solve ${puzzleName}`;
}

// ---------------------------------------------------------------------------
// Input cube state, scramble, facelets and sticker painting

function setStateRowVisual(text: string, kind: 'valid' | 'invalid' | 'pending', meta: string): void {
  const row = document.querySelector<HTMLElement>('.state-row');
  if (row) row.classList.toggle('invalid', kind === 'invalid');
  byId<HTMLSpanElement>('stateStatusDot').className =
    'state-dot ' + (kind === 'invalid' ? 'invalid' : kind === 'pending' ? 'pending' : 'valid');
  byId<HTMLSpanElement>('stateStatus').textContent = text;
  byId<HTMLSpanElement>('stateMeta').textContent = meta;
}

function applyInputStateRow(): void {
  const kind =
    inputRowInfo.kind === 'invalid' ? 'invalid' : inputRowInfo.kind === 'pending' ? 'pending' : 'valid';
  setStateRowVisual(inputRowInfo.text, kind, inputRowInfo.meta);
}

function clearResultArea(): void {
  const content = byId<HTMLDivElement>('resultContent');
  content.innerHTML = '';
  content.classList.add('hidden');
  byId<HTMLDivElement>('resultEmpty').classList.remove('hidden');
  byId<HTMLSpanElement>('resultMeta').textContent = 'No solution yet';
  currentResult = null;
}

function editCubeTo(
  stateText: string,
  statusText: string,
  kind: InputRowKind,
  meta: string,
  appliedScramble = '',
): void {
  if (isSolving) return;
  inputEditEpoch++;
  appliedScrambleText = appliedScramble;
  resetPlaybackToNone();
  clearResultArea();
  resetProgressIdle(isThreeByThree() ? 'Cube changed — solve again.' : 'Puzzle changed — solve again.');
  inputValidity = { state: 'valid' };
  paintValidationSeq++;
  inputState = stateText;
  currentState = stateText;
  view.cancelAnimation();
  view.setState(stateText);
  byId<HTMLTextAreaElement>('faceletInput').value = stateText;
  inputRowInfo = { text: statusText, kind, meta };
  applyInputStateRow();
  updateSolveButton();
  updateCubeModeBadge();
}

function showScrambleError(message: string): void {
  const err = byId<HTMLParagraphElement>('scrambleError');
  err.textContent = message;
  err.classList.remove('hidden');
}
function hideScrambleError(): void {
  const err = byId<HTMLParagraphElement>('scrambleError');
  err.textContent = '';
  err.classList.add('hidden');
}

async function applyScrambleFromInput(): Promise<boolean> {
  if (isSolving) return false;
  hideScrambleError();
  const puzzleAtStart = currentPuzzleId;
  const sizeAtStart = currentPuzzleSize(puzzleAtStart);
  const text = byId<HTMLInputElement>('scrambleInput').value.trim();
  const opId = beginInputOp(text ? 'Applying scramble…' : 'Resetting state…');
  setStateRowVisual(text ? 'Applying scramble…' : 'Resetting to solved…', 'pending', '');
  try {
    const res = await parseWithWorker('scramble', text, puzzleAtStart, sizeAtStart);
    if (!inputOpIsCurrent(opId, puzzleAtStart, sizeAtStart)) return false;
    if (!res.ok || !res.state) {
      solveQueuedAfterInput = false;
      showScrambleError(res.error ?? 'Could not parse the scramble.');
      applyInputStateRow();
      return false;
    }
    setPaintMode(false);
    const tokens = puzzleTokenCount(puzzleAtStart, text);
    editCubeTo(
      res.state,
      text ? 'Scramble applied — valid state' : solvedStatusText(puzzleAtStart),
      text ? 'scrambled' : 'solved',
      text ? `${tokens}-move scramble` : '',
      text,
    );
    return true;
  } catch (err) {
    if (inputOpIsCurrent(opId, puzzleAtStart, sizeAtStart)) {
      solveQueuedAfterInput = false;
      showScrambleError(err instanceof Error ? err.message : 'Could not parse the scramble.');
      applyInputStateRow();
    }
    return false;
  } finally {
    endInputOp();
  }
}

async function applyRandomScramble(): Promise<void> {
  if (isSolving) return;
  const puzzleAtStart = currentPuzzleId;
  const sizeAtStart = currentPuzzleSize(puzzleAtStart);
  const btn = byId<HTMLButtonElement>('randomScrambleBtn');
  btn.disabled = true;
  const opId = beginInputOp('Generating scramble…');
  setStateRowVisual('Generating random scramble…', 'pending', '');
  try {
    const res = await randomScrambleWithWorker(puzzleAtStart, sizeAtStart);
    if (!inputOpIsCurrent(opId, puzzleAtStart, sizeAtStart)) return;
    if (!res.ok || !res.scramble || !res.state) {
      solveQueuedAfterInput = false;
      showScrambleError(res.error ?? 'Could not generate a random scramble.');
      applyInputStateRow();
      return;
    }
    hideScrambleError();
    byId<HTMLInputElement>('scrambleInput').value = res.scramble;
    setPaintMode(false);
    const count = puzzleTokenCount(puzzleAtStart, res.scramble);
    editCubeTo(
      res.state,
      'Random scramble applied — valid state',
      'scrambled',
      `${count}-move scramble`,
      res.scramble.trim(),
    );
  } catch (err) {
    if (inputOpIsCurrent(opId, puzzleAtStart, sizeAtStart)) {
      solveQueuedAfterInput = false;
      showScrambleError(err instanceof Error ? err.message : 'Could not generate a random scramble.');
      applyInputStateRow();
    }
  } finally {
    btn.disabled = false;
    endInputOp();
  }
}

function resetToSolved(): void {
  if (isSolving) return;
  solveQueuedAfterInput = false;
  setPaintMode(false);
  byId<HTMLInputElement>('scrambleInput').value = '';
  hideScrambleError();
  byId<HTMLSpanElement>('faceletError').textContent = '';
  editCubeTo(solvedStateForPuzzle(currentPuzzleId), solvedStatusText(currentPuzzleId), 'solved', '');
}

async function applyFaceletsFromInput(): Promise<void> {
  if (isSolving) return;
  const errEl = byId<HTMLSpanElement>('faceletError');
  errEl.textContent = '';
  const puzzleAtStart = currentPuzzleId;
  const sizeAtStart = currentPuzzleSize(puzzleAtStart);
  const text = byId<HTMLTextAreaElement>('faceletInput').value;
  const opId = beginInputOp('Validating state…');
  setStateRowVisual('Validating state…', 'pending', '');
  try {
    const res = await parseWithWorker('facelets', text, puzzleAtStart, sizeAtStart);
    if (!inputOpIsCurrent(opId, puzzleAtStart, sizeAtStart)) return;
    if (!res.ok || !res.state) {
      solveQueuedAfterInput = false;
      errEl.textContent =
        res.error ?? (puzzleAtStart === 'sq1' ? 'Invalid Square-1 state.' : 'Invalid facelet string.');
      applyInputStateRow();
      return;
    }
    setPaintMode(false);
    byId<HTMLInputElement>('scrambleInput').value = '';
    hideScrambleError();
    if (puzzleAtStart === 'sq1') {
      editCubeTo(res.state, 'Custom Square-1 state — valid', 'custom', 'canonical state');
    } else {
      editCubeTo(res.state, 'Custom facelet state — valid', 'custom', 'facelets');
    }
  } catch (err) {
    if (inputOpIsCurrent(opId, puzzleAtStart, sizeAtStart)) {
      solveQueuedAfterInput = false;
      errEl.textContent = err instanceof Error ? err.message : 'Invalid state.';
      applyInputStateRow();
    }
  } finally {
    endInputOp();
  }
}

function setPaintMode(on: boolean): void {
  if (isSolving) return;
  paintModeActive = on;
  view.setPaintMode(on);
  view.setPaintColor(paintColor);
  byId<HTMLButtonElement>('paintToggleBtn').setAttribute('aria-pressed', String(on));
  byId<HTMLDivElement>('paintPalette').classList.toggle('hidden', !on);
  byId<HTMLDivElement>('paintHint').classList.toggle('hidden', !on);
  updateCubeModeBadge();
}

function applyNxnSize(size: number): void {
  if (currentPuzzleId !== 'nxn' || isSolving) return;
  solveQueuedAfterInput = false;
  const input = byId<HTMLInputElement>('cubeSizeInput');
  const errEl = byId<HTMLSpanElement>('sizeError');
  errEl.textContent = '';
  errEl.classList.add('hidden');
  input.removeAttribute('aria-invalid');
  input.value = String(size);
  if (size === nxnSize) {
    syncPuzzleSelectValue();
    syncCubeSizePresetButtons();
    return;
  }

  nxnSize = size;
  setPaintMode(false);
  resetPlaybackToNone();
  clearResultArea();
  hideScrambleError();
  byId<HTMLInputElement>('scrambleInput').value = '';
  byId<HTMLSpanElement>('faceletError').textContent = '';
  view.setSize?.(nxnSize);
  view.setPaintColor(paintColor);
  view.setPaintMode(false);
  editCubeTo(solvedStateForPuzzle('nxn', nxnSize), solvedStatusText('nxn'), 'solved', '');
  applyPuzzleChrome();
  onConfigChanged();
}

function applyCubeSizeFromInput(): void {
  const input = byId<HTMLInputElement>('cubeSizeInput');
  const errEl = byId<HTMLSpanElement>('sizeError');
  if (currentPuzzleId !== 'nxn') return;
  if (isSolving) {
    input.value = String(nxnSize);
    return;
  }
  const raw = input.value.trim();
  const parsed = Number(raw);
  const maxNote = `Choose a cube size between 2 and ${MAX_WEB_CUBE_SIZE} for the browser 3D view.`;
  if (!/^\d+$/.test(raw) || !Number.isSafeInteger(parsed) || parsed < 2) {
    errEl.textContent = 'Cube size must be an integer greater than or equal to 2.';
    errEl.classList.remove('hidden');
    input.setAttribute('aria-invalid', 'true');
    return;
  }
  if (parsed > MAX_WEB_CUBE_SIZE) {
    errEl.textContent = maxNote;
    errEl.classList.remove('hidden');
    input.setAttribute('aria-invalid', 'true');
    return;
  }
  applyNxnSize(parsed);
}

function handleStickerPaint(index: number): void {
  if (!isCube3DPuzzle() || currentPuzzleId === 'sq1') return;
  if (isSolving || playbackPlaying) return;
  solveQueuedAfterInput = false;
  const size = currentPuzzleSize();
  const faceletCount = cubeFaceletCount(currentPuzzleId, size);
  if (index < 0 || index >= faceletCount) return;
  const defs = isThreeByThree() ? FACELET_DEFS : nxnFaceletDefs(size);
  if (defs[index]?.center) return;
  const base = currentState;
  const newFacelets = setFaceletColor(base, index, paintColor);
  if (newFacelets === base) return;

  inputEditEpoch++;
  appliedScrambleText = '';
  byId<HTMLInputElement>('scrambleInput').value = '';
  hideScrambleError();
  resetPlaybackToNone();
  clearResultArea();
  resetProgressIdle(isThreeByThree() ? 'Cube changed — solve again.' : 'Puzzle changed — solve again.');

  inputState = newFacelets;
  currentState = newFacelets;
  view.setState(newFacelets);
  byId<HTMLTextAreaElement>('faceletInput').value = newFacelets;

  const seq = ++paintValidationSeq;
  inputValidity = { state: 'pending' };
  inputRowInfo = { text: 'Checking painted state…', kind: 'pending', meta: 'painted' };
  applyInputStateRow();
  updateSolveButton();
  updateCubeModeBadge();

  void parseWithWorker('facelets', newFacelets, currentPuzzleId, size)
    .then((res) => {
      if (seq !== paintValidationSeq || inputState !== newFacelets) return;
      if (res.ok) {
        inputValidity = { state: 'valid' };
        inputRowInfo = { text: 'Painted state — valid cube', kind: 'custom', meta: 'painted' };
      } else {
        const message = res.error ?? 'invalid cube state';
        inputValidity = { state: 'invalid', error: message };
        inputRowInfo = { text: `Invalid cube state: ${message}`, kind: 'invalid', meta: 'painted' };
      }
      applyInputStateRow();
      updateSolveButton();
      flushQueuedSolve();
    })
    .catch(() => {
      if (seq !== paintValidationSeq) return;
      solveQueuedAfterInput = false;
      inputValidity = { state: 'invalid', error: 'validation failed' };
      inputRowInfo = { text: 'Invalid cube state: validation failed', kind: 'invalid', meta: 'painted' };
      applyInputStateRow();
      updateSolveButton();
    });
}

// ---------------------------------------------------------------------------
// Progress rendering

let lastTableDone = 0;
let lastTableTotal = 0;

function setProgressStatus(text: string, cls: string): void {
  const pill = byId<HTMLSpanElement>('progressStatus');
  pill.textContent = text;
  pill.className = `progress-status ${cls}`;
}

function renderStageRail(options: {
  stages?: PlanStageInfo[];
  activeIndex?: number;
  allDone?: boolean;
  error?: boolean;
}): void {
  const container = byId<HTMLDivElement>('progressStageSteps');
  container.innerHTML = '';
  let stages = options.stages;
  if (!stages) {
    if (isSolving) stages = solvePlanStages;
    else stages = planPreview?.ok ? planPreview.stages ?? [] : [];
  }
  const activeIndex = options.activeIndex ?? 0;
  stages.forEach((st, i) => {
    const pos = i + 1;
    let cls = 'stage-step';
    if (options.allDone) cls += ' done';
    else if (options.error && activeIndex === pos) cls += ' error';
    else if (activeIndex === pos) cls += ' active';
    else if (activeIndex > pos) cls += ' done';
    const chip = el('span', cls);
    chip.title = `${st.name} (${st.id})`;
    chip.appendChild(el('span', 'step-num', String(pos)));
    chip.appendChild(el('span', undefined, st.name));
    container.appendChild(chip);
  });
}

function updateTableStat(percent: number, done: number, total: number): void {
  const rounded = percent >= 99.95 ? 100 : percent;
  byId<HTMLSpanElement>('statTables').textContent = `${rounded.toFixed(rounded === 100 || rounded === 0 ? 0 : 1)}%`;
  byId<HTMLSpanElement>('statTablesSub').textContent = `${formatCompact(done)} / ${formatCompact(total)}`;
}

function resetProgressIdle(message: string): void {
  if (elapsedTimerId !== null) {
    window.clearInterval(elapsedTimerId);
    elapsedTimerId = null;
  }
  lastProgress = null;
  lastTableDone = 0;
  lastTableTotal = 0;
  setProgressStatus('Idle', 'idle');
  byId<HTMLDivElement>('progressSpinner').classList.add('hidden');
  byId<HTMLDivElement>('progressStageName').textContent = 'Ready to solve';
  byId<HTMLDivElement>('progressMessage').textContent = message;
  const bar = byId<HTMLDivElement>('progressBar');
  bar.className = 'progress-bar';
  bar.style.width = '0%';
  byId<HTMLDivElement>('progressBarWrap').setAttribute('aria-valuenow', '0');
  byId<HTMLSpanElement>('statNodes').textContent = '0';
  byId<HTMLSpanElement>('statSpeed').textContent = '—';
  byId<HTMLSpanElement>('statDepth').textContent = '—';
  byId<HTMLSpanElement>('statTables').textContent = '—';
  byId<HTMLSpanElement>('statTablesSub').textContent = 'lookup tables';
  byId<HTMLSpanElement>('statElapsed').textContent = '0 ms';
  byId<HTMLSpanElement>('statStage').textContent = '—';
  renderStageRail({ activeIndex: 0 });
}

function currentWallElapsed(): number {
  if (solveStartPerf > 0) return Math.max(0, performance.now() - solveStartPerf);
  return lastProgress?.elapsedMs ?? 0;
}

function onElapsedTick(): void {
  if (!isSolving) return;
  const elapsed = currentWallElapsed();
  byId<HTMLSpanElement>('statElapsed').textContent = formatDuration(elapsed);
  if (lastProgress && lastProgress.nodes > 0 && elapsed > 0) {
    byId<HTMLSpanElement>('statSpeed').textContent = formatSpeed((lastProgress.nodes * 1000) / elapsed);
  }
}

function progressDisplay(p: ProgressEvent): {
  percent: number;
  barClass: string;
  width: string;
  message: string;
} {
  const stageCount = Math.max(1, p.stageCount || 1);
  const stagePos = Math.max(1, p.stageIndex || 1);
  const stageBase = clampPercent(((stagePos - 1) / stageCount) * 100);
  if (p.cancelled) {
    return { percent: stageBase, barClass: 'progress-bar cancelled', width: `${stageBase}%`, message: p.message || 'Cancelling…' };
  }
  if (p.done || p.kind === 'done') {
    return { percent: 100, barClass: 'progress-bar done', width: '100%', message: 'Verified' };
  }
  if (p.kind === 'table') {
    const pct = p.tableTotal > 0 ? clampPercent((p.tableDone / p.tableTotal) * 100) : 0;
    const message =
      p.tableTotal > 0
        ? `Generating lookup tables — ${pct.toFixed(pct >= 99.95 || pct === 0 ? 0 : 1)}% (${formatCompact(
            p.tableDone,
          )} / ${formatCompact(p.tableTotal)} entries)`
        : p.message || p.phase || 'Generating lookup tables…';
    return { percent: pct, barClass: 'progress-bar running', width: `${Math.max(2, pct)}%`, message };
  }
  const phaseLower = (p.phase || '').toLowerCase();
  if (p.kind === 'search' || phaseLower.includes('search') || phaseLower.includes('phase')) {
    const message =
      p.message ||
      `${p.phase || 'Searching'}${p.bound > 0 ? ` · depth ${p.depth} / bound ${p.bound}` : ''}${
        p.solutions > 0 ? ` · ${p.solutions} solution${p.solutions === 1 ? '' : 's'}` : ''
      }`;
    return { percent: stageBase, barClass: 'progress-bar indefinite', width: '', message };
  }
  const message = p.message || p.phase || 'Solving…';
  return { percent: stageBase, barClass: 'progress-bar running', width: `${Math.max(0, stageBase)}%`, message };
}

function renderProgress(p: ProgressEvent): void {
  lastProgress = p;
  const running = !p.done && !p.cancelled;
  setProgressStatus(p.cancelled ? 'Cancelled' : p.done ? 'Done' : 'Running', p.cancelled ? 'cancelled' : p.done ? 'done' : 'running');
  byId<HTMLDivElement>('progressSpinner').classList.toggle('hidden', !running);
  byId<HTMLDivElement>('progressStageName').textContent = p.stageName || (p.kind === 'table' ? 'Lookup tables' : 'Solving');
  const display = progressDisplay(p);
  byId<HTMLDivElement>('progressMessage').textContent = display.message;
  const bar = byId<HTMLDivElement>('progressBar');
  bar.className = display.barClass;
  bar.style.width = display.width;
  byId<HTMLDivElement>('progressBarWrap').setAttribute('aria-valuenow', String(Math.round(display.percent)));

  byId<HTMLSpanElement>('statNodes').textContent = formatInt(p.nodes);
  let speed = p.nodesPerSec;
  if (!(speed > 0) && p.nodes > 0 && p.elapsedMs > 0) speed = (p.nodes * 1000) / p.elapsedMs;
  byId<HTMLSpanElement>('statSpeed').textContent = formatSpeed(speed);
  const depthText = p.bound > 0 ? `${p.depth} / ${p.bound}` : p.depth > 0 ? `${p.depth}` : '—';
  byId<HTMLSpanElement>('statDepth').textContent = depthText;
  if (p.tableTotal > 0) {
    lastTableDone = p.tableDone;
    lastTableTotal = p.tableTotal;
    const pct = clampPercent((p.tableDone / p.tableTotal) * 100);
    updateTableStat(pct, p.tableDone, p.tableTotal);
  } else if (lastTableTotal > 0) {
    updateTableStat(clampPercent((lastTableDone / lastTableTotal) * 100), lastTableDone, lastTableTotal);
  }
  byId<HTMLSpanElement>('statElapsed').textContent = formatDuration(p.elapsedMs);
  byId<HTMLSpanElement>('statStage').textContent = p.stageCount > 0 ? `${p.stageIndex} / ${p.stageCount}` : '—';
  renderStageRail({
    stages: solvePlanStages.length > 0 ? solvePlanStages : undefined,
    activeIndex: p.done ? 0 : p.stageIndex,
    allDone: p.done && !p.cancelled,
    error: p.cancelled,
  });
}

function onProgressMessage(p: ProgressEvent): void {
  if (!isSolving) return;
  renderProgress(p);
}

function finishProgressDone(result: SolveResult): void {
  const elapsed = result.elapsedMs ?? currentWallElapsed();
  setProgressStatus('Done', 'done');
  byId<HTMLDivElement>('progressSpinner').classList.add('hidden');
  byId<HTMLDivElement>('progressStageName').textContent =
    result.complete === false ? 'Partial solve complete' : 'Solve complete';
  const genericPuzzle = Boolean(result.puzzle && result.puzzle !== '3x3');
  const metricSummary = genericPuzzle
    ? `${result.moveCount ?? 0} moves`
    : `${result.htm ?? 0} HTM · ${result.moveCount ?? 0} moves`;
  byId<HTMLDivElement>('progressMessage').textContent = `Verified solution · ${metricSummary} · ${formatDuration(elapsed)}`;
  const bar = byId<HTMLDivElement>('progressBar');
  bar.className = 'progress-bar done';
  bar.style.width = '100%';
  byId<HTMLDivElement>('progressBarWrap').setAttribute('aria-valuenow', '100');
  byId<HTMLSpanElement>('statNodes').textContent = formatInt(result.nodes ?? 0);
  const speed =
    result.nodesPerSec && result.nodesPerSec > 0
      ? result.nodesPerSec
      : (result.nodes ?? 0) > 0 && elapsed > 0
        ? ((result.nodes ?? 0) * 1000) / elapsed
        : 0;
  byId<HTMLSpanElement>('statSpeed').textContent = formatSpeed(speed);
  byId<HTMLSpanElement>('statElapsed').textContent = formatDuration(elapsed);
  const stageCount = result.stages?.length ?? 0;
  byId<HTMLSpanElement>('statStage').textContent = stageCount > 0 ? `${stageCount} / ${stageCount}` : '—';
  if (lastTableTotal > 0) {
    updateTableStat(clampPercent((lastTableDone / lastTableTotal) * 100), lastTableDone, lastTableTotal);
  }
  const stages: PlanStageInfo[] | undefined =
    result.stages && result.stages.length > 0
      ? result.stages.map((s) => ({ id: s.id, name: s.name }))
      : solvePlanStages.length > 0
        ? solvePlanStages
        : undefined;
  renderStageRail({ stages, allDone: true });
}

function finishProgressFailure(cancelled: boolean, message: string): void {
  byId<HTMLDivElement>('progressSpinner').classList.add('hidden');
  setProgressStatus(cancelled ? 'Cancelled' : 'Failed', cancelled ? 'cancelled' : 'error');
  byId<HTMLDivElement>('progressStageName').textContent = cancelled ? 'Solve cancelled' : 'Solve failed';
  byId<HTMLDivElement>('progressMessage').textContent = cancelled
    ? 'Cancelled — puzzle input is unchanged.'
    : message || 'The solver could not complete this plan.';
  const bar = byId<HTMLDivElement>('progressBar');
  bar.className = `progress-bar ${cancelled ? 'cancelled' : 'error'}`;
  bar.style.width = cancelled ? '0%' : '100%';
  byId<HTMLDivElement>('progressBarWrap').setAttribute('aria-valuenow', cancelled ? '0' : '100');
  byId<HTMLSpanElement>('statElapsed').textContent = formatDuration(currentWallElapsed());
  renderStageRail({
    stages: solvePlanStages.length > 0 ? solvePlanStages : undefined,
    activeIndex: lastProgress?.stageIndex ?? 0,
    error: true,
  });
}

// ---------------------------------------------------------------------------
// Playback

function ensureCubeViewVisible(): void {
  const viewport = byId<HTMLDivElement>('cubeViewport');
  const rect = viewport.getBoundingClientRect();
  const margin = 12;
  if (rect.top >= margin && rect.bottom <= window.innerHeight - margin) return;
  viewport.scrollIntoView({ behavior: 'smooth', block: 'center' });
}

function ensureResultsVisible(): void {
  const results = byId<HTMLDivElement>('resultsSection');
  const rect = results.getBoundingClientRect();
  if (rect.top >= 0 && rect.top <= window.innerHeight - 140) return;
  results.scrollIntoView({ behavior: 'smooth', block: 'start' });
}

function cubeStateAt(index: number): string {
  let s = solveInputState;
  const target = Math.max(0, Math.min(playbackMoves.length, Math.round(index)));
  for (let i = 0; i < target; i++) {
    try {
      s = applyPuzzleToken(playbackPuzzleId, s, playbackMoves[i], playbackSize);
    } catch {
      break;
    }
  }
  return s;
}

function activePlaybackRange(): PlaybackStageRange | null {
  if (playbackIndex >= playbackMoves.length) return null;
  for (const r of playbackStageRanges) {
    if (playbackIndex >= r.start && playbackIndex < r.end) return r;
  }
  return null;
}

function updatePlaybackControlsEmpty(): void {
  const scrubber = byId<HTMLInputElement>('playbackScrubber');
  scrubber.min = '0';
  scrubber.max = '0';
  scrubber.value = '0';
  scrubber.disabled = true;
  byId<HTMLSpanElement>('playbackCounter').textContent = '0 / 0';
  byId<HTMLSpanElement>('playbackStage').textContent = 'Ready to play';
  const playBtn = byId<HTMLButtonElement>('playPauseBtn');
  playBtn.textContent = '▶';
  playBtn.title = 'Play solution';
  playBtn.setAttribute('aria-label', 'Play solution');
  byId<HTMLButtonElement>('playPrevBtn').disabled = true;
  byId<HTMLButtonElement>('playNextBtn').disabled = true;
}

function updatePlaybackUI(): void {
  const total = playbackMoves.length;
  const scrubber = byId<HTMLInputElement>('playbackScrubber');
  scrubber.max = String(total);
  scrubber.value = String(playbackIndex);
  scrubber.disabled = total === 0;
  byId<HTMLSpanElement>('playbackCounter').textContent = `${playbackIndex} / ${total}`;
  const range = activePlaybackRange();
  let stageLabel = 'Ready to play';
  if (total === 0) stageLabel = 'No moves required';
  else if (range) stageLabel = range.name;
  else if (playbackIndex >= total) {
    stageLabel = currentResult?.complete === false
      ? 'Stage complete'
      : playbackPuzzleId === '3x3'
        ? 'Cube solved'
        : 'Puzzle solved';
  }
  byId<HTMLSpanElement>('playbackStage').textContent = stageLabel;
  const playBtn = byId<HTMLButtonElement>('playPauseBtn');
  playBtn.textContent = playbackPlaying ? '⏸' : '▶';
  playBtn.title = playbackPlaying ? 'Pause playback' : 'Play solution';
  playBtn.setAttribute('aria-label', playbackPlaying ? 'Pause playback' : 'Play solution');
  byId<HTMLButtonElement>('playPrevBtn').disabled = total === 0 || playbackIndex <= 0;
  byId<HTMLButtonElement>('playNextBtn').disabled = total === 0 || playbackIndex >= total;
  byId<HTMLSpanElement>('playbackBadgeText').textContent = playbackPlaying
    ? `Playing solution${range ? ` · ${range.name}` : ''}`
    : 'Solution playback';
  byId<HTMLDivElement>('playbackBadge').classList.toggle('hidden', !playbackPlaying);

  document.querySelectorAll<HTMLElement>('.stage-card').forEach((card) => {
    const start = Number(card.dataset.start ?? '-1');
    const end = Number(card.dataset.end ?? '-1');
    const active = range !== null && start === range.start && end === range.end;
    card.classList.toggle('playing', active);
  });
  updateCubeModeBadge();
}

function resetPlaybackToNone(): void {
  playbackRunToken++;
  playbackPlaying = false;
  if (view) view.cancelAnimation();
  playbackMoves = [];
  playbackStageRanges = [];
  playbackIndex = 0;
  byId<HTMLDivElement>('playbackBar').classList.add('hidden');
  byId<HTMLDivElement>('playbackBadge').classList.add('hidden');
  document.querySelectorAll<HTMLElement>('.stage-card.playing').forEach((node) => node.classList.remove('playing'));
  updatePlaybackControlsEmpty();
}

function setupPlayback(result: SolveResult, ranges: { start: number; end: number }[]): void {
  playbackRunToken++;
  playbackPlaying = false;
  view.cancelAnimation();
  playbackPuzzleId = result.puzzle ?? solvePuzzleId;
  playbackSize =
    result.size && result.size >= 2
      ? result.size
      : playbackPuzzleId === solvePuzzleId
        ? solveSize
        : currentPuzzleSize(playbackPuzzleId);
  let tokens: string[] = [];
  try {
    tokens = parsePuzzleAlg(playbackPuzzleId, result.solution ?? '');
  } catch {
    tokens = [];
  }
  playbackMoves = tokens;
  if (!playbackSpeedUserSet) {
    const speedSel = byId<HTMLSelectElement>('playbackSpeed');
    const auto = tokens.length > 1000 ? '16' : tokens.length > 300 ? '8' : tokens.length > 120 ? '4' : '2';
    if (Array.from(speedSel.options).some((o) => o.value === auto)) speedSel.value = auto;
  }
  const stages = result.stages ?? [];
  playbackStageRanges = ranges.map((r, i) => ({
    index: i + 1,
    id: stages[i]?.id ?? '',
    name: stages[i]?.name ?? `Stage ${i + 1}`,
    start: r.start,
    end: Math.max(r.start, r.end),
  }));
  playbackIndex = 0;
  currentState = solveInputState;
  view.setState(solveInputState);
  if (tokens.length === 0) {
    byId<HTMLDivElement>('playbackBar').classList.add('hidden');
    byId<HTMLDivElement>('playbackBadge').classList.add('hidden');
    updatePlaybackControlsEmpty();
    updateCubeModeBadge();
    return;
  }
  byId<HTMLDivElement>('playbackBar').classList.remove('hidden');
  updatePlaybackUI();
}

function jumpPlaybackTo(index: number): void {
  if (playbackMoves.length === 0) return;
  playbackRunToken++;
  playbackPlaying = false;
  view.cancelAnimation();
  playbackIndex = Math.max(0, Math.min(playbackMoves.length, Math.round(index)));
  currentState = cubeStateAt(playbackIndex);
  view.setState(currentState);
  updatePlaybackUI();
}

function moveDurationMs(): number {
  const speed = Number(byId<HTMLSelectElement>('playbackSpeed').value) || 1;
  return Math.max(8, 210 / speed);
}

async function playRange(start: number, end: number): Promise<void> {
  const total = playbackMoves.length;
  if (total === 0) return;
  const from = Math.max(0, Math.min(total, start));
  const to = Math.max(from, Math.min(total, end));
  if (to <= from) return;

  playbackRunToken++;
  const token = playbackRunToken;
  ensureCubeViewVisible();
  if (view.isAnimating()) view.cancelAnimation();
  currentState = cubeStateAt(from);
  view.setState(currentState);
  playbackIndex = from;
  playbackPlaying = true;
  updatePlaybackUI();

  for (let i = from; i < to; i++) {
    if (token !== playbackRunToken) return;
    const tokenMove = playbackMoves[i];
    try {
      await view.animateMove(tokenMove, moveDurationMs());
    } catch {
      if (token === playbackRunToken) {
        playbackPlaying = false;
        playbackIndex = i;
        currentState = cubeStateAt(i);
        view.setState(currentState);
        updatePlaybackUI();
      }
      return;
    }
    if (token !== playbackRunToken) return;
    currentState = applyPuzzleToken(playbackPuzzleId, currentState, tokenMove, playbackSize);
    view.setState(currentState);
    playbackIndex = i + 1;
    updatePlaybackUI();
  }
  if (token === playbackRunToken) {
    playbackPlaying = false;
    updatePlaybackUI();
  }
}

function togglePlayback(): void {
  if (playbackMoves.length === 0) return;
  if (playbackPlaying) {
    playbackRunToken++;
    playbackPlaying = false;
    view.cancelAnimation();
    currentState = cubeStateAt(playbackIndex);
    view.setState(currentState);
    updatePlaybackUI();
    return;
  }
  const start = playbackIndex >= playbackMoves.length ? 0 : playbackIndex;
  void playRange(start, playbackMoves.length);
}

function playSolutionFromStart(): void {
  if (playbackMoves.length === 0) return;
  void playRange(0, playbackMoves.length);
}

function playStageRange(stagePosition: number): void {
  const range = playbackStageRanges[stagePosition];
  if (!range || range.end <= range.start) return;
  void playRange(range.start, range.end);
}

function updateCubeModeBadge(): void {
  const badge = byId<HTMLSpanElement>('cubeModeBadge');
  let text = 'Input state';
  let cls = 'mode-badge';
  if (isSolving) {
    text = 'Solving…';
    cls += ' solving';
  } else if (playbackMoves.length > 0) {
    text = playbackPlaying ? 'Playing solution' : 'Solution playback';
    cls += ' playing';
  } else if (paintModeActive) {
    text = 'Painting stickers';
    cls += ' painting';
  }
  badge.textContent = text;
  badge.className = cls;
}

// ---------------------------------------------------------------------------
// Solve lifecycle

function clearStaleSolveOutput(): void {
  if (isSolving) return;
  resetPlaybackToNone();
  clearResultArea();
  if (currentState !== inputState) {
    currentState = inputState;
    view.setState(inputState);
  }
  updateCubeModeBadge();
}

function beginProgressUi(): void {
  lastTableDone = 0;
  lastTableTotal = 0;
  setProgressStatus('Running', 'running');
  byId<HTMLDivElement>('progressSpinner').classList.remove('hidden');
  byId<HTMLDivElement>('progressStageName').textContent = 'Starting solver…';
  byId<HTMLDivElement>('progressMessage').textContent = 'Preparing plan and solver tables…';
  const bar = byId<HTMLDivElement>('progressBar');
  bar.className = 'progress-bar indefinite';
  bar.style.width = '';
  byId<HTMLDivElement>('progressBarWrap').setAttribute('aria-valuenow', '0');
  byId<HTMLSpanElement>('statNodes').textContent = '0';
  byId<HTMLSpanElement>('statSpeed').textContent = '—';
  byId<HTMLSpanElement>('statDepth').textContent = '—';
  byId<HTMLSpanElement>('statTables').textContent = '—';
  byId<HTMLSpanElement>('statTablesSub').textContent = 'lookup tables';
  byId<HTMLSpanElement>('statElapsed').textContent = '0 ms';
  byId<HTMLSpanElement>('statStage').textContent = solvePlanStages.length > 0 ? `1 / ${solvePlanStages.length}` : '—';
  renderStageRail({ stages: solvePlanStages.length > 0 ? solvePlanStages : undefined, activeIndex: 1 });
}

async function requestSolve(): Promise<void> {
  if (isSolving || !engineReady || !planOk) return;
  if (pendingInputOps > 0 || inputValidity.state === 'pending') {
    solveQueuedAfterInput = true;
    return;
  }
  if (inputValidity.state !== 'valid') return;
  const puzzleAtStart = currentPuzzleId;
  const sizeAtStart = currentPuzzleSize(puzzleAtStart);
  const typedScramble = byId<HTMLInputElement>('scrambleInput').value.trim();
  if (typedScramble && typedScramble !== appliedScrambleText) {
    const applied = await applyScrambleFromInput();
    if (!applied || !puzzleContextMatches(puzzleAtStart, sizeAtStart)) return;
    if (isSolving || pendingInputOps > 0 || inputValidity.state !== 'valid') return;
  }
  startSolve();
}

function startSolve(): void {
  if (
    isSolving ||
    !engineReady ||
    !planOk ||
    inputValidity.state !== 'valid' ||
    pendingInputOps > 0
  ) {
    return;
  }
  solveQueuedAfterInput = false;
  resetPlaybackToNone();
  clearResultArea();
  byId<HTMLDivElement>('resultEmpty').classList.add('hidden');
  byId<HTMLSpanElement>('resultMeta').textContent = 'Solving…';
  solveInputState = inputState;
  solvePuzzleId = currentPuzzleId;
  solveSize = currentPuzzleSize();
  currentState = inputState;
  view.cancelAnimation();
  view.setState(inputState);
  solvePlanStages = planPreview?.stages ? [...planPreview.stages] : [];
  solveIsOptimal = state.method === 'optimal' || state.singleStage === 'optimal';
  tablesKnownReady = false;
  lastProgress = null;
  isSolving = true;
  solveStartPerf = performance.now();
  document.body.classList.add('solving');
  const cancelBtn = byId<HTMLButtonElement>('cancelBtn');
  cancelBtn.classList.remove('hidden');
  cancelBtn.disabled = false;
  updateSolveButton();
  updateCubeModeBadge();
  beginProgressUi();
  const config = getConfig();
  worker.postMessage({ type: 'solve', state: solveInputState, config });
  if (elapsedTimerId !== null) window.clearInterval(elapsedTimerId);
  elapsedTimerId = window.setInterval(onElapsedTick, 100);
  onElapsedTick();
}

function cancelSolve(): void {
  if (!isSolving) return;
  const cancelBtn = byId<HTMLButtonElement>('cancelBtn');
  cancelBtn.disabled = true;
  byId<HTMLDivElement>('progressMessage').textContent = 'Cancelling…';
  worker.postMessage({ type: 'cancel' });
}

function computeStageRanges(
  result: SolveResult,
  totalMoves: number,
): { start: number; end: number }[] {
  const stages = result.stages ?? [];
  let cursor = 0;
  const ranges = stages.map((st) => {
    const count = st.moveCount ?? st.moves?.length ?? 0;
    const start = Math.min(cursor, totalMoves);
    const end = Math.min(cursor + count, totalMoves);
    cursor += count;
    return { start, end: Math.max(start, end) };
  });
  if (ranges.length > 0 && cursor < totalMoves) {
    ranges[ranges.length - 1].end = totalMoves;
  }
  return ranges;
}

function onSolveResult(result: SolveResult): void {
  if (elapsedTimerId !== null) {
    window.clearInterval(elapsedTimerId);
    elapsedTimerId = null;
  }
  isSolving = false;
  document.body.classList.remove('solving');
  const cancelBtn = byId<HTMLButtonElement>('cancelBtn');
  cancelBtn.classList.add('hidden');
  cancelBtn.disabled = false;
  updateSolveButton();

  if (!result.ok) {
    const cancelled = result.error === 'cancelled';
    finishProgressFailure(cancelled, result.error ?? 'The solver could not complete this plan.');
    renderFailureResult(result);
    currentState = solveInputState;
    view.setState(inputState);
    updateCubeModeBadge();
    return;
  }

  let tokens: string[] = [];
  try {
    tokens = parsePuzzleAlg(result.puzzle ?? solvePuzzleId, result.solution ?? '');
  } catch {
    tokens = [];
  }
  const ranges = computeStageRanges(result, tokens.length);
  renderResult(result, ranges, {
    stageName: (id) => stageNameForId(id),
    methodName: (id) => methodNameForId(id),
    totalPlayableMoves: tokens.length,
    onPlaySolution: () => playSolutionFromStart(),
    onPlayStage: (pos) => playStageRange(pos),
  });
  finishProgressDone(result);
  setupPlayback(result, ranges);
  updateCubeModeBadge();
  ensureResultsVisible();
}

// ---------------------------------------------------------------------------
// Event wiring

function setSegmented(selector: string, attr: 'optimalMode' | 'metric', value: string): void {
  document.querySelectorAll<HTMLButtonElement>(selector).forEach((btn) => {
    const isActive = btn.dataset[attr] === value;
    btn.classList.toggle('active', isActive);
    btn.setAttribute('aria-pressed', String(isActive));
  });
}

function attachEventListeners(): void {
  // Puzzle selector and per-puzzle controls
  byId<HTMLSelectElement>('puzzleSelect').addEventListener('change', onPuzzleSelectChange);
  byId<HTMLButtonElement>('randomScrambleBtn').addEventListener('click', () => {
    void applyRandomScramble();
  });
  byId<HTMLButtonElement>('resetCubeBtn').addEventListener('click', () => resetToSolved());
  byId<HTMLButtonElement>('paintToggleBtn').addEventListener('click', () => setPaintMode(!paintModeActive));
  byId<HTMLButtonElement>('resetViewBtn').addEventListener('click', () => view.resetView());
  byId<HTMLDivElement>('paintPalette').addEventListener('click', (ev) => {
    const target = (ev.target as HTMLElement | null)?.closest<HTMLButtonElement>('.swatch-chip');
    if (!target) return;
    const color = target.dataset.color ?? 'U';
    paintColor = color;
    view.setPaintColor(color);
    document.querySelectorAll<HTMLButtonElement>('#paintPalette .swatch-chip').forEach((chip) => {
      const active = chip === target;
      chip.classList.toggle('active', active);
      chip.setAttribute('aria-pressed', String(active));
    });
  });

  const cubeSizeInput = byId<HTMLInputElement>('cubeSizeInput');
  cubeSizeInput.addEventListener('change', () => applyCubeSizeFromInput());
  cubeSizeInput.addEventListener('keydown', (ev) => {
    if (ev.key === 'Enter') {
      ev.preventDefault();
      applyCubeSizeFromInput();
    }
  });
  byId<HTMLDivElement>('bigCubePresets').addEventListener('click', (ev) => {
    const target = (ev.target as HTMLElement | null)?.closest<HTMLButtonElement>('[data-cube-size]');
    if (!target || isSolving || currentPuzzleId !== 'nxn') return;
    const size = Number(target.dataset.cubeSize);
    if (Number.isInteger(size) && size >= 2 && size <= MAX_WEB_CUBE_SIZE) applyNxnSize(size);
  });

  // Cube-family options (2x2, 4x4 and NxN)
  document.querySelectorAll<HTMLButtonElement>('#cubeMetricGroup [data-cube-metric]').forEach((btn) => {
    btn.addEventListener('click', () => {
      if (isSolving) return;
      state.metric = btn.dataset.cubeMetric === 'QTM' ? 'QTM' : 'HTM';
      syncCubeOptionControls();
      onConfigChanged();
    });
  });
  document.querySelectorAll<HTMLButtonElement>('#cubeOptimalModeGroup [data-cube-optimal-mode]').forEach((btn) => {
    btn.addEventListener('click', () => {
      if (isSolving) return;
      state.optimalMode = btn.dataset.cubeOptimalMode === 'optimal' ? 'optimal' : 'fast';
      syncCubeOptionControls();
      onConfigChanged();
    });
  });
  byId<HTMLInputElement>('cubeParityToggle').addEventListener('change', () => {
    if (isSolving) return;
    state.parity = byId<HTMLInputElement>('cubeParityToggle').checked;
    onConfigChanged();
  });
  byId<HTMLInputElement>('cubeLlPlanInput').addEventListener('input', () => {
    if (isSolving) return;
    state.llPlan = byId<HTMLInputElement>('cubeLlPlanInput').value;
    onConfigChanged();
  });

  // Scramble and facelet inputs
  byId<HTMLButtonElement>('applyScrambleBtn').addEventListener('click', () => {
    void applyScrambleFromInput();
  });
  byId<HTMLInputElement>('scrambleInput').addEventListener('keydown', (ev) => {
    if (ev.key === 'Enter') {
      ev.preventDefault();
      void applyScrambleFromInput();
    }
  });
  byId<HTMLButtonElement>('applyFaceletBtn').addEventListener('click', () => {
    void applyFaceletsFromInput();
  });
  const copyFaceletBtn = byId<HTMLButtonElement>('copyFaceletBtn');
  copyFaceletBtn.addEventListener('click', () => {
    const value = byId<HTMLTextAreaElement>('faceletInput').value.trim() || inputState;
    void copyWithFeedback(copyFaceletBtn, value);
  });

  // Optimal options
  document.querySelectorAll<HTMLButtonElement>('#optimalModeGroup [data-optimal-mode]').forEach((btn) => {
    btn.addEventListener('click', () => {
      if (isSolving) return;
      state.optimalMode = btn.dataset.optimalMode === 'optimal' ? 'optimal' : 'fast';
      setSegmented('#optimalModeGroup [data-optimal-mode]', 'optimalMode', state.optimalMode);
      onConfigChanged();
    });
  });
  document.querySelectorAll<HTMLButtonElement>('#metricGroup [data-metric]').forEach((btn) => {
    btn.addEventListener('click', () => {
      if (isSolving) return;
      state.metric = btn.dataset.metric === 'QTM' ? 'QTM' : 'HTM';
      setSegmented('#metricGroup [data-metric]', 'metric', state.metric);
      onConfigChanged();
    });
  });

  // Selects
  const neutralitySelect = byId<HTMLSelectElement>('neutralitySelect');
  neutralitySelect.addEventListener('change', () => {
    state.neutrality = neutralitySelect.value as Neutrality;
    onConfigChanged();
  });
  const searchDepthSelect = byId<HTMLSelectElement>('searchDepthSelect');
  searchDepthSelect.value = state.searchDepth;
  searchDepthSelect.addEventListener('change', () => {
    state.searchDepth = searchDepthSelect.value as SearchDepth;
    onConfigChanged();
  });
  const llPlanSelect = byId<HTMLSelectElement>('llPlanSelect');
  llPlanSelect.addEventListener('change', () => {
    state.llPlan = llPlanSelect.value;
    onConfigChanged();
  });
  const ollLooksSelect = byId<HTMLSelectElement>('ollLooksSelect');
  ollLooksSelect.addEventListener('change', () => {
    state.ollLooks = ollLooksSelect.value === '2' ? 2 : 1;
    onConfigChanged();
  });
  const pllLooksSelect = byId<HTMLSelectElement>('pllLooksSelect');
  pllLooksSelect.addEventListener('change', () => {
    state.pllLooks = pllLooksSelect.value === '2' ? 2 : 1;
    onConfigChanged();
  });
  const customChainInput = byId<HTMLInputElement>('customChainInput');
  customChainInput.addEventListener('input', () => {
    state.customChain = customChainInput.value;
    onConfigChanged();
  });
  document.querySelectorAll<HTMLButtonElement>('.chain-presets [data-chain]').forEach((chip) => {
    chip.addEventListener('click', () => {
      if (isSolving) return;
      const chain = chip.dataset.chain ?? '';
      customChainInput.value = chain;
      state.customChain = chain;
      state.llPlan = 'custom';
      llPlanSelect.value = 'custom';
      onConfigChanged();
    });
  });

  // Switches
  const rouxEolrToggle = byId<HTMLInputElement>('rouxEolrToggle');
  rouxEolrToggle.addEventListener('change', () => {
    state.rouxEolr = rouxEolrToggle.checked;
    onConfigChanged();
  });
  const rouxRightBlockToggle = byId<HTMLInputElement>('rouxRightBlockToggle');
  rouxRightBlockToggle.addEventListener('change', () => {
    state.rouxRightBlock = rouxRightBlockToggle.checked;
    onConfigChanged();
  });
  const zzCrossToggle = byId<HTMLInputElement>('zzCrossToggle');
  zzCrossToggle.addEventListener('change', () => {
    state.zzCross = zzCrossToggle.checked;
    onConfigChanged();
  });
  const bldM2Toggle = byId<HTMLInputElement>('bldM2Toggle');
  bldM2Toggle.addEventListener('change', () => {
    state.bldM2Edges = bldM2Toggle.checked;
    onConfigChanged();
  });

  // Stop-after / single-stage
  const stopAfterSelect = byId<HTMLSelectElement>('stopAfterSelect');
  stopAfterSelect.addEventListener('change', () => {
    if (isSolving) return;
    state.stopAfter = stopAfterSelect.value;
    if (state.stopAfter) {
      state.singleStage = '';
      byId<HTMLSelectElement>('singleStageSelect').value = '';
    }
    onConfigChanged();
  });
  const singleStageSelect = byId<HTMLSelectElement>('singleStageSelect');
  singleStageSelect.addEventListener('change', () => {
    if (isSolving) return;
    state.singleStage = singleStageSelect.value;
    if (state.singleStage) {
      state.stopAfter = '';
      stopAfterSelect.value = '';
    }
    syncStopSelect();
    onConfigChanged();
  });

  // Solve / cancel
  byId<HTMLButtonElement>('solveBtn').addEventListener('click', () => {
    void requestSolve();
  });
  byId<HTMLButtonElement>('cancelBtn').addEventListener('click', () => cancelSolve());
  byId<HTMLSelectElement>('playbackSpeed').addEventListener('change', () => {
    playbackSpeedUserSet = true;
  });

  // Playback
  byId<HTMLButtonElement>('playPauseBtn').addEventListener('click', () => togglePlayback());
  byId<HTMLButtonElement>('playPrevBtn').addEventListener('click', () => jumpPlaybackTo(playbackIndex - 1));
  byId<HTMLButtonElement>('playNextBtn').addEventListener('click', () => jumpPlaybackTo(playbackIndex + 1));
  byId<HTMLInputElement>('playbackScrubber').addEventListener('input', (ev) => {
    jumpPlaybackTo(Number((ev.target as HTMLInputElement).value));
  });

  // Keyboard shortcuts
  window.addEventListener('keydown', (ev) => {
    if ((ev.ctrlKey || ev.metaKey) && ev.key === 'Enter') {
      const solveBtn = byId<HTMLButtonElement>('solveBtn');
      if (!solveBtn.disabled) {
        ev.preventDefault();
        void requestSolve();
      }
      return;
    }
    if (ev.key === 'Escape' && isSolving) {
      ev.preventDefault();
      cancelSolve();
    }
  });
}

function initApp(): void {
  byId<HTMLTextAreaElement>('faceletInput').value = SOLVED_FACELETS;
  byId<HTMLInputElement>('customChainInput').value = state.customChain;
  view = new Cube3D(
    byId<HTMLDivElement>('cubeViewport'),
    {
      onStickerClick: (index) => handleStickerPaint(index),
    },
    3,
  );
  view.setState(SOLVED_FACELETS);
  view.setPaintMode(false);
  view.setPaintColor(paintColor);
  renderMethodTabs();
  syncOptionVisibility();
  updateMethodBlurb();
  applyInputStateRow();
  updatePlaybackControlsEmpty();
  resetProgressIdle('Loading WebAssembly engine…');
  attachEventListeners();
  updateSolveButton();
  updateCubeModeBadge();

  worker = new Worker(new URL('./worker.ts', import.meta.url), { type: 'module' });
  worker.onmessage = handleWorkerMessage;
  worker.onerror = (ev) => {
    onEngineError(ev.message || 'Web Worker failed to start');
  };
}

initApp();
