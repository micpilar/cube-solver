export type MethodId = 'optimal' | 'cfop' | 'roux' | 'zz' | 'petrus' | 'bld';
export type Neutrality = 'fixed' | 'opposite' | 'full';
export type SearchDepth = 'off' | 'normal' | 'extended';

export interface SolveConfig {
  puzzle?: string;
  size?: number;
  method: string;
  neutrality: Neutrality;
  searchDepth: SearchDepth;
  rouxRightBlock: boolean;
  metric: 'HTM' | 'QTM';
  optimalMode: 'fast' | 'optimal';
  llPlan: string;
  parity: boolean;
  ollLooks: number;
  pllLooks: number;
  customChain: string;
  zzCross: boolean;
  rouxEolr: boolean;
  stopAfter: string;
  singleStage: string;
  bldM2Edges: boolean;
  timeLimitMs: number;
  nodeLimit: number;
}

export interface PlanStageInfo {
  id: string;
  name: string;
}

export interface PlanPreview {
  ok: boolean;
  error?: string;
  singleStage?: boolean;
  truncated?: boolean;
  requestedStop?: string;
  stages?: PlanStageInfo[];
  stopChoices?: PlanStageInfo[];
}

export interface ProgressEvent {
  type: 'progress';
  kind: string;
  stageId: string;
  stageName: string;
  phase: string;
  message: string;
  stageIndex: number;
  stageCount: number;
  depth: number;
  bound: number;
  nodes: number;
  nodesPerSec: number;
  elapsedMs: number;
  tableDone: number;
  tableTotal: number;
  solutions: number;
  done: boolean;
  cancelled: boolean;
}

export interface StageResult {
  index: number;
  id: string;
  name: string;
  alg: string;
  moves: string[];
  moveCount: number;
  htm: number;
  qtm: number;
  case: string;
  fallback: boolean;
  note: string;
  nodes: number;
  elapsedMs: number;
}

export interface BldInfo {
  method: string;
  memo: string;
  edgeMemo: string;
  cornerMemo: string;
  edgeLetters: number;
  cornerLetters: number;
  parity: boolean;
  groups: string[];
}

export interface SolveResult {
  ok: boolean;
  error?: string;
  exitCode?: number;
  puzzle?: string;
  size?: number;
  method?: string;
  methodName?: string;
  beta?: boolean;
  inputState?: string;
  neutrality?: string;
  neutralityLabel?: string;
  searchDepth?: string;
  singleStage?: string;
  stopAfter?: string;
  inputFacelets?: string;
  verified?: boolean;
  solved?: boolean;
  complete?: boolean;
  htm?: number;
  qtm?: number;
  stm?: number;
  moveCount?: number;
  elapsedMs?: number;
  nodes?: number;
  solutionsFound?: number;
  nodesPerSec?: number;
  solution?: string;
  plan?: string[];
  stages?: StageResult[];
  bld?: BldInfo;
}

export interface MethodInfo {
  id: string;
  name: string;
  description: string;
  stages: string[];
  stopAfter: string[];
  options: string[];
}

export interface MethodsRegistry {
  version: string;
  neutrality: string[];
  neutralityLabels?: Record<string, string>;
  searchDepths?: string[];
  llPlans: string[];
  customTokens: string[];
  methods: MethodInfo[];
  singleStages: { id: string; name: string }[];
  metrics: string[];
  optimalModes: string[];
}

export interface PuzzleMethodDescriptor {
  id: string;
  name: string;
  description: string;
  aliases: string[];
  beta: boolean;
  implemented: boolean;
  stages: PlanStageInfo[];
  stopAfter: string[];
  options: string[];
}

export interface PuzzleDescriptor {
  id: string;
  name: string;
  aliases: string[];
  implemented: boolean;
  status: 'implemented' | 'planned' | string;
  arbitrarySize: boolean;
  fixedSize?: number;
  notation: string;
  stateFormat: string;
  inputModes: string[];
  renderer: string;
  methods: PuzzleMethodDescriptor[];
}

export interface PuzzlesRegistry {
  version: string;
  puzzles: PuzzleDescriptor[];
}

export interface RandomScrambleResponse {
  ok: boolean;
  scramble?: string;
  state?: string;
  error?: string;
}
