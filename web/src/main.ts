import './style.css';
import { Cube3D } from './cube3d';
import {
  FACELET_DEFS,
  SOLVED_FACELETS,
  applyMove,
  applyTokens,
  parseAlgString,
  randomScramble,
  setFaceletColor,
} from './cubeMoves';
import { renderFailureResult, renderResult } from './results';
import type {
  MethodId,
  MethodsRegistry,
  Neutrality,
  PlanPreview,
  PlanStageInfo,
  ProgressEvent,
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
  facelets?: string;
  error?: string;
}

interface WorkerPlanMessage {
  type: 'plan';
  requestId: number;
  plan: PlanPreview;
}

let cube3d: Cube3D;
let worker: Worker;

let engineReady = false;
let methodsRegistry: MethodsRegistry | null = null;

const state = {
  method: 'cfop' as MethodId,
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
};

let inputFacelets = SOLVED_FACELETS;
let currentFacelets = SOLVED_FACELETS;
let inputValidity: Validity = { state: 'valid' };
let inputRowInfo: { text: string; kind: InputRowKind; meta: string } = {
  text: 'Solved cube — ready as input',
  kind: 'solved',
  meta: '',
};
let paintModeActive = false;
let paintColor = 'U';
let paintValidationSeq = 0;

let planPreview: PlanPreview | null = null;
let planOk = false;
let planRequestSeq = 0;
let latestPlanRequestId = 0;

let solveInputFacelets = SOLVED_FACELETS;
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
let playbackIndex = 0;
let playbackPlaying = false;
let playbackRunToken = 0;

let parseSeq = 0;
const pendingParse = new Map<number, (res: ParseResponse) => void>();

// ---------------------------------------------------------------------------
// Config helpers

function getConfig(): SolveConfig {
  return {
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
  return id;
}

function methodNameForId(id?: string): string {
  if (!id) return 'Solver';
  if (id in METHOD_META) return METHOD_META[id as MethodId].name;
  return capitalize(id);
}

// ---------------------------------------------------------------------------
// Worker protocol

function parseWithWorker(kind: 'scramble' | 'facelets', text: string): Promise<ParseResponse> {
  return new Promise((resolve) => {
    if (!engineReady || !worker) {
      resolve({ ok: false, error: 'Engine is still loading' });
      return;
    }
    const requestId = ++parseSeq;
    pendingParse.set(requestId, resolve);
    worker.postMessage({ type: 'parse', requestId, kind, text });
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
      onEngineReady(String(msg.version ?? '?'), msg.methods as MethodsRegistry);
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
        facelets: typeof msg.facelets === 'string' ? msg.facelets : undefined,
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

function onEngineReady(version: string, registry: MethodsRegistry): void {
  engineReady = true;
  methodsRegistry = registry;
  const pill = byId<HTMLSpanElement>('engineStatus');
  pill.classList.remove('loading', 'error');
  pill.classList.add('ready');
  byId<HTMLSpanElement>('engineStatusText').textContent = `Engine ready · v${version}`;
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
// Method tabs and options visibility

function renderMethodTabs(): void {
  const container = byId<HTMLDivElement>('methodTabs');
  container.innerHTML = '';
  for (const id of METHOD_ORDER) {
    const meta = METHOD_META[id];
    const btn = el('button', 'method-tab' + (state.method === id ? ' active' : ''));
    btn.type = 'button';
    btn.dataset.method = id;
    btn.setAttribute('role', 'tab');
    btn.setAttribute('aria-selected', String(state.method === id));
    btn.style.setProperty('--glyph-bg', meta.glyphBg);
    btn.style.setProperty('--glyph-fg', meta.glyphFg);
    const glyph = el('span', 'method-glyph', meta.glyph);
    glyph.setAttribute('aria-hidden', 'true');
    btn.append(el('span', 'method-name', meta.name), el('span', 'method-tag', meta.tag), glyph);
    btn.addEventListener('click', () => selectMethod(id));
    container.appendChild(btn);
  }
}

function updateMethodBlurb(): void {
  byId<HTMLSpanElement>('methodBlurb').textContent = METHOD_META[state.method].blurb;
}

function selectMethod(id: MethodId): void {
  if (isSolving) return;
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
  onConfigChanged();
}

function syncOptionVisibility(): void {
  document.querySelectorAll<HTMLElement>('#optionsArea [data-method]').forEach((node) => {
    const methods = (node.dataset.method ?? '').split(/\s+/);
    node.hidden = !methods.includes(state.method);
  });
  const showLL = ['cfop', 'zz', 'petrus'].includes(state.method);
  byId<HTMLDivElement>('optOllLooks').hidden = !(showLL && state.llPlan === 'oll_pll');
  byId<HTMLDivElement>('optPllLooks').hidden = !(showLL && state.llPlan === 'oll_pll');
  byId<HTMLDivElement>('optCustomChain').hidden = !(showLL && state.llPlan === 'custom');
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

function updateSolveButton(): void {
  const btn = byId<HTMLButtonElement>('solveBtn');
  const label = byId<HTMLSpanElement>('solveBtnLabel');
  const canSolve = engineReady && planOk && inputValidity.state === 'valid' && !isSolving;
  btn.disabled = !canSolve;
  const failed = byId<HTMLSpanElement>('engineStatus').classList.contains('error');
  if (failed) label.textContent = 'Engine unavailable';
  else if (isSolving) label.textContent = 'Solving…';
  else if (!engineReady) label.textContent = 'Loading engine…';
  else if (inputValidity.state === 'invalid') label.textContent = 'Invalid cube state';
  else if (inputValidity.state === 'pending') label.textContent = 'Validating state…';
  else if (!planOk) label.textContent = 'Fix configuration';
  else label.textContent = 'Solve cube';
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
  facelets: string,
  statusText: string,
  kind: InputRowKind,
  meta: string,
): void {
  if (isSolving) return;
  resetPlaybackToNone();
  clearResultArea();
  resetProgressIdle('Cube changed — solve again.');
  inputValidity = { state: 'valid' };
  paintValidationSeq++;
  inputFacelets = facelets;
  currentFacelets = facelets;
  cube3d.cancelAnimation();
  cube3d.setFacelets(facelets);
  byId<HTMLTextAreaElement>('faceletInput').value = facelets;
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

async function applyScrambleFromInput(): Promise<void> {
  if (isSolving) return;
  hideScrambleError();
  const text = byId<HTMLInputElement>('scrambleInput').value.trim();
  const res = await parseWithWorker('scramble', text);
  if (!res.ok || !res.facelets) {
    showScrambleError(res.error ?? 'Could not parse the scramble.');
    return;
  }
  setPaintMode(false);
  const tokens = text ? text.split(/\s+/).filter(Boolean).length : 0;
  editCubeTo(
    res.facelets,
    text ? 'Scramble applied — valid state' : 'Solved cube — ready as input',
    text ? 'scrambled' : 'solved',
    text ? `${tokens}-move scramble` : '',
  );
}

function applyRandomScramble(): void {
  if (isSolving) return;
  const scramble = randomScramble();
  const tokens = parseAlgString(scramble);
  const facelets = applyTokens(SOLVED_FACELETS, tokens);
  byId<HTMLInputElement>('scrambleInput').value = scramble;
  hideScrambleError();
  setPaintMode(false);
  editCubeTo(facelets, 'Random scramble applied — valid state', 'scrambled', `${tokens.length}-move scramble`);
}

function resetToSolved(): void {
  if (isSolving) return;
  setPaintMode(false);
  byId<HTMLInputElement>('scrambleInput').value = '';
  hideScrambleError();
  byId<HTMLSpanElement>('faceletError').textContent = '';
  editCubeTo(SOLVED_FACELETS, 'Solved cube — ready as input', 'solved', '');
}

async function applyFaceletsFromInput(): Promise<void> {
  if (isSolving) return;
  const errEl = byId<HTMLSpanElement>('faceletError');
  errEl.textContent = '';
  const res = await parseWithWorker('facelets', byId<HTMLTextAreaElement>('faceletInput').value);
  if (!res.ok || !res.facelets) {
    errEl.textContent = res.error ?? 'Invalid facelet string.';
    return;
  }
  setPaintMode(false);
  byId<HTMLInputElement>('scrambleInput').value = '';
  hideScrambleError();
  editCubeTo(res.facelets, 'Custom facelet state — valid', 'custom', 'facelets');
}

function setPaintMode(on: boolean): void {
  if (isSolving) return;
  paintModeActive = on;
  cube3d.setPaintMode(on);
  cube3d.setPaintColor(paintColor);
  byId<HTMLButtonElement>('paintToggleBtn').setAttribute('aria-pressed', String(on));
  byId<HTMLDivElement>('paintPalette').classList.toggle('hidden', !on);
  byId<HTMLDivElement>('paintHint').classList.toggle('hidden', !on);
  updateCubeModeBadge();
}

function handleStickerPaint(index: number): void {
  if (isSolving || playbackPlaying) return;
  if (index < 0 || index >= 54) return;
  if (FACELET_DEFS[index]?.center) return;
  const base = currentFacelets;
  const newFacelets = setFaceletColor(base, index, paintColor);
  if (newFacelets === base) return;

  resetPlaybackToNone();
  clearResultArea();
  resetProgressIdle('Cube changed — solve again.');

  inputFacelets = newFacelets;
  currentFacelets = newFacelets;
  cube3d.setFacelets(newFacelets);
  byId<HTMLTextAreaElement>('faceletInput').value = newFacelets;

  const seq = ++paintValidationSeq;
  inputValidity = { state: 'pending' };
  inputRowInfo = { text: 'Checking painted state…', kind: 'pending', meta: 'painted' };
  applyInputStateRow();
  updateSolveButton();
  updateCubeModeBadge();

  void parseWithWorker('facelets', newFacelets)
    .then((res) => {
      if (seq !== paintValidationSeq || inputFacelets !== newFacelets) return;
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
    })
    .catch(() => {
      if (seq !== paintValidationSeq) return;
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
  byId<HTMLDivElement>('progressMessage').textContent = `Verified solution · ${result.htm ?? 0} HTM · ${
    result.moveCount ?? 0
  } moves · ${formatDuration(elapsed)}`;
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
    ? 'Cancelled — cube input is unchanged.'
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

function cubeStateAt(index: number): string {
  let s = solveInputFacelets;
  const target = Math.max(0, Math.min(playbackMoves.length, Math.round(index)));
  for (let i = 0; i < target; i++) {
    try {
      s = applyMove(s, playbackMoves[i]);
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
  else if (playbackIndex >= total) stageLabel = currentResult?.complete === false ? 'Stage complete' : 'Cube solved';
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
  if (cube3d) cube3d.cancelAnimation();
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
  cube3d.cancelAnimation();
  let tokens: string[] = [];
  try {
    tokens = parseAlgString(result.solution ?? '');
  } catch {
    tokens = [];
  }
  playbackMoves = tokens;
  const stages = result.stages ?? [];
  playbackStageRanges = ranges.map((r, i) => ({
    index: i + 1,
    id: stages[i]?.id ?? '',
    name: stages[i]?.name ?? `Stage ${i + 1}`,
    start: r.start,
    end: Math.max(r.start, r.end),
  }));
  playbackIndex = 0;
  currentFacelets = solveInputFacelets;
  cube3d.setFacelets(solveInputFacelets);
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
  cube3d.cancelAnimation();
  playbackIndex = Math.max(0, Math.min(playbackMoves.length, Math.round(index)));
  currentFacelets = cubeStateAt(playbackIndex);
  cube3d.setFacelets(currentFacelets);
  updatePlaybackUI();
}

function moveDurationMs(): number {
  const speed = Number(byId<HTMLSelectElement>('playbackSpeed').value) || 1;
  return Math.max(24, 210 / speed);
}

async function playRange(start: number, end: number): Promise<void> {
  const total = playbackMoves.length;
  if (total === 0) return;
  const from = Math.max(0, Math.min(total, start));
  const to = Math.max(from, Math.min(total, end));
  if (to <= from) return;

  playbackRunToken++;
  const token = playbackRunToken;
  if (cube3d.isAnimating()) cube3d.cancelAnimation();
  currentFacelets = cubeStateAt(from);
  cube3d.setFacelets(currentFacelets);
  playbackIndex = from;
  playbackPlaying = true;
  updatePlaybackUI();

  for (let i = from; i < to; i++) {
    if (token !== playbackRunToken) return;
    const tokenMove = playbackMoves[i];
    try {
      await cube3d.animateMove(tokenMove, moveDurationMs());
    } catch {
      if (token === playbackRunToken) {
        playbackPlaying = false;
        playbackIndex = i;
        currentFacelets = cubeStateAt(i);
        cube3d.setFacelets(currentFacelets);
        updatePlaybackUI();
      }
      return;
    }
    if (token !== playbackRunToken) return;
    currentFacelets = applyMove(currentFacelets, tokenMove);
    cube3d.setFacelets(currentFacelets);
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
    cube3d.cancelAnimation();
    currentFacelets = cubeStateAt(playbackIndex);
    cube3d.setFacelets(currentFacelets);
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
  if (currentFacelets !== inputFacelets) {
    currentFacelets = inputFacelets;
    cube3d.setFacelets(inputFacelets);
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

function startSolve(): void {
  if (isSolving || !engineReady || !planOk || inputValidity.state !== 'valid') return;
  resetPlaybackToNone();
  clearResultArea();
  byId<HTMLDivElement>('resultEmpty').classList.add('hidden');
  byId<HTMLSpanElement>('resultMeta').textContent = 'Solving…';
  solveInputFacelets = inputFacelets;
  currentFacelets = inputFacelets;
  cube3d.cancelAnimation();
  cube3d.setFacelets(inputFacelets);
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
  worker.postMessage({ type: 'solve', facelets: solveInputFacelets, config });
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
    currentFacelets = solveInputFacelets;
    cube3d.setFacelets(inputFacelets);
    updateCubeModeBadge();
    return;
  }

  let tokens: string[] = [];
  try {
    tokens = parseAlgString(result.solution ?? '');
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
  byId<HTMLSpanElement>('resultMeta').textContent =
    result.complete === false ? 'Partial plan · verified' : `${result.htm ?? 0} HTM · verified`;
  finishProgressDone(result);
  setupPlayback(result, ranges);
  updateCubeModeBadge();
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
  // Cube controls
  byId<HTMLButtonElement>('randomScrambleBtn').addEventListener('click', () => applyRandomScramble());
  byId<HTMLButtonElement>('resetCubeBtn').addEventListener('click', () => resetToSolved());
  byId<HTMLButtonElement>('paintToggleBtn').addEventListener('click', () => setPaintMode(!paintModeActive));
  byId<HTMLButtonElement>('resetViewBtn').addEventListener('click', () => cube3d.resetView());
  byId<HTMLDivElement>('paintPalette').addEventListener('click', (ev) => {
    const target = (ev.target as HTMLElement | null)?.closest<HTMLButtonElement>('.swatch-chip');
    if (!target) return;
    const color = target.dataset.color ?? 'U';
    paintColor = color;
    cube3d.setPaintColor(color);
    document.querySelectorAll<HTMLButtonElement>('#paintPalette .swatch-chip').forEach((chip) => {
      const active = chip === target;
      chip.classList.toggle('active', active);
      chip.setAttribute('aria-pressed', String(active));
    });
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
    const value = byId<HTMLTextAreaElement>('faceletInput').value.trim() || inputFacelets;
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
  byId<HTMLButtonElement>('solveBtn').addEventListener('click', () => startSolve());
  byId<HTMLButtonElement>('cancelBtn').addEventListener('click', () => cancelSolve());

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
        startSolve();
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
  cube3d = new Cube3D(byId<HTMLDivElement>('cubeViewport'), {
    onStickerClick: (index) => handleStickerPaint(index),
  });
  cube3d.setFacelets(SOLVED_FACELETS);
  cube3d.setPaintMode(false);
  cube3d.setPaintColor(paintColor);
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
