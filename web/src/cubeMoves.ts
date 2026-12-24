// Lightweight 54-facelet move engine used for the 3D cube, sticker painting and
// playback. It is independent from WASM (which remains the solving authority),
// but implements the same WCA notation and URFDLB facelet layout.

export type FaceIndex = 0 | 1 | 2 | 3 | 4 | 5;
export type Vec3 = [number, number, number];

export const FACE_LETTERS = ['U', 'R', 'F', 'D', 'L', 'B'] as const;
export const FACE_NAMES = ['Up (white)', 'Right (red)', 'Front (green)', 'Down (yellow)', 'Left (orange)', 'Back (blue)'] as const;

// Display colours: U white, R red, F green, D yellow, L orange, B blue.
export const FACE_COLORS: readonly string[] = [
  '#f4f6fb',
  '#e03636',
  '#2fa85a',
  '#f5cf38',
  '#f28a1c',
  '#2767e8',
];

export const SOLVED_FACELETS =
  'UUUUUUUUU' + 'RRRRRRRRR' + 'FFFFFFFFF' + 'DDDDDDDDD' + 'LLLLLLLLL' + 'BBBBBBBBB';

export interface FaceletDef {
  index: number;
  face: FaceIndex;
  row: number;
  col: number;
  cubie: Vec3;
  normal: Vec3;
  center: boolean;
}

function faceletGeometry(face: FaceIndex, row: number, col: number): { cubie: Vec3; normal: Vec3 } {
  switch (face) {
    case 0: // U: row 0 = back, col 0 = left
      return { cubie: [col - 1, 1, row - 1], normal: [0, 1, 0] };
    case 1: // R: row 0 = top, col 0 = front
      return { cubie: [1, 1 - row, 1 - col], normal: [1, 0, 0] };
    case 2: // F: row 0 = top, col 0 = left
      return { cubie: [col - 1, 1 - row, 1], normal: [0, 0, 1] };
    case 3: // D: row 0 = front, col 0 = left
      return { cubie: [col - 1, -1, 1 - row], normal: [0, -1, 0] };
    case 4: // L: row 0 = top, col 0 = back
      return { cubie: [-1, 1 - row, col - 1], normal: [-1, 0, 0] };
    default: // B: row 0 = top, col 0 = right
      return { cubie: [1 - col, 1 - row, -1], normal: [0, 0, -1] };
  }
}

export const FACELET_DEFS: FaceletDef[] = (() => {
  const defs: FaceletDef[] = [];
  for (let face = 0; face < 6; face++) {
    for (let row = 0; row < 3; row++) {
      for (let col = 0; col < 3; col++) {
        const { cubie, normal } = faceletGeometry(face as FaceIndex, row, col);
        defs.push({
          index: face * 9 + row * 3 + col,
          face: face as FaceIndex,
          row,
          col,
          cubie,
          normal,
          center: row === 1 && col === 1,
        });
      }
    }
  }
  return defs;
})();

const KEY_TO_FACELET = new Map<string, number>();
for (const d of FACELET_DEFS) {
  KEY_TO_FACELET.set(`${d.cubie.join(',')}|${d.normal.join(',')}`, d.index);
}

export interface MoveLayer {
  axis: 0 | 1 | 2;
  layers: number[];
  turns: 1 | 2 | 3; // right-hand 90-degree turns around the positive axis, modulo 4
  angle: number; // shortest visual rotation angle in radians (right-hand)
}

interface BaseMove {
  axis: 0 | 1 | 2;
  layers: number[];
  turns: 1 | 2 | 3;
}

const BASE_MOVES: Record<string, BaseMove> = {
  U: { axis: 1, layers: [1], turns: 3 },
  D: { axis: 1, layers: [-1], turns: 1 },
  R: { axis: 0, layers: [1], turns: 3 },
  L: { axis: 0, layers: [-1], turns: 1 },
  F: { axis: 2, layers: [1], turns: 3 },
  B: { axis: 2, layers: [-1], turns: 1 },
  u: { axis: 1, layers: [1, 0], turns: 3 },
  d: { axis: 1, layers: [-1, 0], turns: 1 },
  r: { axis: 0, layers: [1, 0], turns: 3 },
  l: { axis: 0, layers: [-1, 0], turns: 1 },
  f: { axis: 2, layers: [1, 0], turns: 3 },
  b: { axis: 2, layers: [-1, 0], turns: 1 },
  M: { axis: 0, layers: [0], turns: 1 },
  E: { axis: 1, layers: [0], turns: 1 },
  S: { axis: 2, layers: [0], turns: 3 },
  x: { axis: 0, layers: [1, 0, -1], turns: 3 },
  y: { axis: 1, layers: [1, 0, -1], turns: 3 },
  z: { axis: 2, layers: [1, 0, -1], turns: 3 },
};

export interface ParsedMove {
  raw: string;
  base: string;
  power: 1 | 2 | 3;
  layer: MoveLayer;
}

const TOKEN_RE = /^([UDLRFBMESxyz]|[udlrfb]|[URFDLB]w)(2|'|’|´)?$/;

/** Normalises one move token (e.g. "Rw'" -> "r'", "U2" -> "U2"). */
export function normalizeMoveToken(token: string): string {
  const m = TOKEN_RE.exec(token.trim());
  if (!m) throw new Error(`Invalid move token: "${token}"`);
  let base = m[1];
  if (base.length === 2 && base[1] === 'w') base = base[0].toLowerCase();
  const suffix = m[2] ?? '';
  const power = suffix === '' ? 1 : suffix === '2' ? 2 : 3;
  const powerSuffix = power === 1 ? '' : power === 2 ? '2' : "'";
  return base + powerSuffix;
}

export function parseMove(token: string): ParsedMove {
  const norm = normalizeMoveToken(token);
  const suffix = norm.endsWith("'") ? "'" : norm.endsWith('2') ? '2' : '';
  const base = suffix ? norm.slice(0, -1) : norm;
  const power: 1 | 2 | 3 = suffix === '' ? 1 : suffix === '2' ? 2 : 3;
  const bm = BASE_MOVES[base];
  if (!bm) throw new Error(`Unsupported move: "${token}"`);
  const turns = (((bm.turns * power - 1) % 4) + 1) as 1 | 2 | 3;
  const angle = turns === 1 ? Math.PI / 2 : turns === 2 ? Math.PI : -Math.PI / 2;
  return {
    raw: norm,
    base,
    power,
    layer: { axis: bm.axis, layers: [...bm.layers], turns, angle },
  };
}

/** Splits a move sequence string into normalised tokens. */
export function parseAlgString(alg: string): string[] {
  const cleaned = alg
    .replace(/[()[\],]/g, ' ')
    .replace(/[’´]/g, "'")
    .trim();
  if (!cleaned) return [];
  return cleaned.split(/\s+/).map(normalizeMoveToken);
}

function rotateVec(v: Vec3, axis: 0 | 1 | 2, turns: number): Vec3 {
  let [x, y, z] = v;
  const t = ((turns % 4) + 4) % 4;
  for (let i = 0; i < t; i++) {
    if (axis === 0) {
      // +90 around +X: (x, y, z) -> (x, -z, y)
      [y, z] = [-z, y];
    } else if (axis === 1) {
      // +90 around +Y: (x, y, z) -> (z, y, -x)
      [x, z] = [z, -x];
    } else {
      // +90 around +Z: (x, y, z) -> (-y, x, z)
      [x, y] = [-y, x];
    }
  }
  return [x, y, z];
}

/** Applies one normalised move to a 54-character facelet string. */
export function applyMove(facelets: string, token: string): string {
  const { layer } = parseMove(token);
  const out = facelets.split('');
  for (const def of FACELET_DEFS) {
    const coord = def.cubie[layer.axis];
    if (!layer.layers.includes(coord)) continue;
    const newCubie = rotateVec(def.cubie, layer.axis, layer.turns);
    const newNormal = rotateVec(def.normal, layer.axis, layer.turns);
    const dst = KEY_TO_FACELET.get(`${newCubie.join(',')}|${newNormal.join(',')}`);
    if (dst === undefined) throw new Error('Internal facelet rotation error');
    out[dst] = facelets[def.index];
  }
  return out.join('');
}

export function applyTokens(facelets: string, tokens: readonly string[]): string {
  let s = facelets;
  for (const t of tokens) s = applyMove(s, t);
  return s;
}

export function invertToken(token: string): string {
  const p = parseMove(token);
  if (p.power === 1) return p.base + "'";
  if (p.power === 3) return p.base;
  return p.base + '2';
}

export function invertAlg(tokens: readonly string[]): string[] {
  return [...tokens].reverse().map(invertToken);
}

/** Returns which facelet indices differ between two states. */
export function diffFacelets(a: string, b: string): number[] {
  const out: number[] = [];
  for (let i = 0; i < 54; i++) if (a[i] !== b[i]) out.push(i);
  return out;
}

export function setFaceletColor(facelets: string, index: number, color: string): string {
  const arr = facelets.split('');
  arr[index] = color;
  return arr.join('');
}

/** Generates a random WCA scramble (face turns only, 20-25 moves). */
export function randomScramble(): string {
  const faces = ['U', 'R', 'F', 'D', 'L', 'B'];
  const axes: Record<string, number> = { U: 1, D: 1, R: 0, L: 0, F: 2, B: 2 };
  const suffixes = ['', "'", '2'];
  const len = 20 + Math.floor(Math.random() * 6);
  const out: string[] = [];
  let prevAxis = -1;
  for (let i = 0; i < len; i++) {
    let face: string;
    let axis: number;
    do {
      face = faces[Math.floor(Math.random() * faces.length)];
      axis = axes[face];
    } while (axis === prevAxis);
    prevAxis = axis;
    out.push(face + suffixes[Math.floor(Math.random() * suffixes.length)]);
  }
  return out.join(' ');
}

export function faceletToColorIndex(ch: string): number {
  const i = FACE_LETTERS.indexOf(ch as (typeof FACE_LETTERS)[number]);
  return i < 0 ? 0 : i;
}

// ---------------------------------------------------------------------------
// Arbitrary NxN support (N >= 2). The 3x3 helpers above remain unchanged for
// the legacy 3x3 path; these helpers mirror the C++ NxN engine's geometry and
// layer notation for the 2x2/4x4/NxN views and playback.

export interface NxnFaceletDef {
  index: number;
  face: FaceIndex;
  row: number;
  col: number;
  cubie: Vec3;
  normal: Vec3;
  center: boolean;
}

interface NxnGeometry {
  defs: NxnFaceletDef[];
  keyToFacelet: Map<string, number>;
}

const nxnGeometryCache = new Map<number, NxnGeometry>();

function nxnFaceletGeometry(n: number, face: FaceIndex, row: number, col: number): { cubie: Vec3; normal: Vec3 } {
  const v = n - 1 - 2 * row; // same as C++ vals(r)
  const h = n - 1 - 2 * col; // same as C++ vals(c)
  switch (face) {
    case 0: // U: row 0 = back, col 0 = left
      return { cubie: [-h, n - 1, -v], normal: [0, 1, 0] };
    case 1: // R: row 0 = top, col 0 = front
      return { cubie: [n - 1, v, h], normal: [1, 0, 0] };
    case 2: // F: row 0 = top, col 0 = left
      return { cubie: [-h, v, n - 1], normal: [0, 0, 1] };
    case 3: // D: row 0 = front, col 0 = left
      return { cubie: [-h, -(n - 1), v], normal: [0, -1, 0] };
    case 4: // L: row 0 = top, col 0 = back
      return { cubie: [-(n - 1), v, -h], normal: [-1, 0, 0] };
    default: // B: row 0 = top, col 0 = right
      return { cubie: [h, v, -(n - 1)], normal: [0, 0, -1] };
  }
}

export function nxnGeometry(n: number): NxnGeometry {
  const cached = nxnGeometryCache.get(n);
  if (cached) return cached;
  if (!Number.isInteger(n) || n < 2) throw new Error(`Invalid cube size: ${n}`);
  const defs: NxnFaceletDef[] = [];
  const keyToFacelet = new Map<string, number>();
  for (let face = 0; face < 6; face++) {
    for (let row = 0; row < n; row++) {
      for (let col = 0; col < n; col++) {
        const { cubie, normal } = nxnFaceletGeometry(n, face as FaceIndex, row, col);
        const index = face * n * n + row * n + col;
        const center = n % 2 === 1 && row === (n - 1) / 2 && col === (n - 1) / 2;
        defs.push({ index, face: face as FaceIndex, row, col, cubie, normal, center });
        keyToFacelet.set(`${cubie.join(',')}|${normal.join(',')}`, index);
      }
    }
  }
  const geometry = { defs, keyToFacelet };
  nxnGeometryCache.set(n, geometry);
  return geometry;
}

export function nxnFaceletDefs(n: number): NxnFaceletDef[] {
  return nxnGeometry(n).defs;
}

export function solvedCubeState(n: number): string {
  return FACE_LETTERS.map((letter) => letter.repeat(n * n)).join('');
}

export interface NxnMoveLayer {
  axis: 0 | 1 | 2;
  layers: number[];
  turns: 1 | 2 | 3;
  angle: number;
  depth: number;
  width: number;
  face: FaceIndex;
}

export interface ParsedNxnMove {
  raw: string;
  power: 1 | 2 | 3;
  layer: NxnMoveLayer;
}

const FACE_SIGN: readonly number[] = [-1, -1, -1, 1, 1, 1];
const FACE_AXIS: readonly (0 | 1 | 2)[] = [1, 0, 2, 1, 0, 2];
const FACE_SIDE: readonly number[] = [1, 1, 1, -1, -1, -1];
const FACE_ORDER = 'URFDLB';

function rotateNxnVec(v: Vec3, axis: 0 | 1 | 2, turns: number): Vec3 {
  return rotateVec(v, axis, turns);
}

function nxnLayerCoords(n: number, face: FaceIndex, depth: number, width: number): number[] {
  const side = FACE_SIDE[face];
  const layers: number[] = [];
  for (let k = 0; k < width; k++) {
    const coord = side > 0 ? (n - 1) - 2 * (depth - 1 + k) : -(n - 1) + 2 * (depth - 1 + k);
    layers.push(coord);
  }
  return layers;
}

const nxnParsedCache = new Map<string, ParsedNxnMove>();

export function parseNxnMove(token: string, n: number): ParsedNxnMove {
  const cacheKey = `${n}|${token}`;
  const cached = nxnParsedCache.get(cacheKey);
  if (cached) return cached;
  if (!Number.isInteger(n) || n < 2) throw new Error(`Invalid cube size: ${n}`);
  const raw = token.trim().replace(/[’´]/g, "'");
  if (!raw) throw new Error('Empty move token');
  let rest = raw;
  let power: 1 | 2 | 3 = 1;
  if (rest.endsWith("2'")) {
    power = 2;
    rest = rest.slice(0, -2);
  } else if (rest.endsWith('2')) {
    power = 2;
    rest = rest.slice(0, -1);
  } else if (rest.endsWith("'")) {
    power = 3;
    rest = rest.slice(0, -1);
  }

  let face: FaceIndex;
  let depth = 1;
  let width = 1;

  const rotMatch = /^([xyzXYZ])$/.exec(rest);
  if (rotMatch) {
    const l = rotMatch[1].toLowerCase();
    face = (l === 'x' ? 1 : l === 'y' ? 0 : 2) as FaceIndex;
    depth = 1;
    width = n;
  } else if (/^[MESmes]$/.test(rest)) {
    if (n !== 3) throw new Error(`M/E/S slice notation is defined for 3x3x3 only: "${token}"`);
    const u = rest.toUpperCase();
    face = (u === 'M' ? 4 : u === 'E' ? 3 : 2) as FaceIndex;
    depth = 2;
    width = 1;
  } else {
    const moveMatch = /^(?:(\d+)(?:-(\d+))?)?([URFDLBurfdlb])([wW]?)$/.exec(rest);
    if (!moveMatch) throw new Error(`Invalid move token: "${token}"`);
    const num = moveMatch[1] ? Number(moveMatch[1]) : null;
    const endNum = moveMatch[2] ? Number(moveMatch[2]) : null;
    const letter = moveMatch[3];
    const suffixW = moveMatch[4] ?? '';
    const lower = letter === letter.toLowerCase();
    const f = FACE_ORDER.indexOf(letter.toUpperCase());
    if (f < 0) throw new Error(`Invalid move token: "${token}"`);
    face = f as FaceIndex;
    const hasW = suffixW.length > 0;
    if (num !== null) {
      if (endNum !== null) {
        if (!(hasW || lower)) throw new Error(`Layer ranges require a wide suffix: "${token}"`);
        if (endNum < num) throw new Error(`Invalid layer range: "${token}"`);
        depth = num;
        width = endNum - num + 1;
      } else if (hasW || lower) {
        depth = 1;
        width = num;
      } else {
        depth = num;
        width = 1;
      }
    } else if (hasW || lower) {
      depth = 1;
      width = 2;
    }
    if (depth < 1 || width < 1 || depth > n || width > n || depth + width - 1 > n) {
      throw new Error(`Move layer is out of range for cube size ${n}: "${token}"`);
    }
  }

  const baseTurns = FACE_SIGN[face] < 0 ? 3 : 1;
  const turns = ((((baseTurns * power - 1) % 4) + 4) % 4) + 1;
  const axis = FACE_AXIS[face];
  const angle = turns === 1 ? Math.PI / 2 : turns === 2 ? Math.PI : -Math.PI / 2;
  const layers = nxnLayerCoords(n, face, depth, width);
  const parsed: ParsedNxnMove = {
    raw,
    power,
    layer: { axis, layers, turns: turns as 1 | 2 | 3, angle, depth, width, face },
  };
  nxnParsedCache.set(cacheKey, parsed);
  return parsed;
}

export function applyNxnMove(facelets: string, token: string, n: number): string {
  const { layer } = parseNxnMove(token, n);
  const { defs, keyToFacelet } = nxnGeometry(n);
  const out = facelets.split('');
  if (out.length !== defs.length) throw new Error(`Expected ${defs.length} facelets for ${n}x${n}x${n}, got ${out.length}`);
  for (const def of defs) {
    if (!layer.layers.includes(def.cubie[layer.axis])) continue;
    const newCubie = rotateNxnVec(def.cubie, layer.axis, layer.turns);
    const newNormal = rotateNxnVec(def.normal, layer.axis, layer.turns);
    const dst = keyToFacelet.get(`${newCubie.join(',')}|${newNormal.join(',')}`);
    if (dst === undefined) throw new Error('Internal NxN facelet rotation error');
    out[dst] = facelets[def.index];
  }
  return out.join('');
}

export function applyNxnTokens(facelets: string, tokens: readonly string[], n: number): string {
  let s = facelets;
  for (const t of tokens) s = applyNxnMove(s, t, n);
  return s;
}

export function parseNxnAlgString(alg: string): string[] {
  const cleaned = alg
    .replace(/[()[\],;]/g, ' ')
    .replace(/[’´]/g, "'")
    .trim();
  if (!cleaned) return [];
  return cleaned.split(/\s+/).filter(Boolean);
}

export function invertNxnToken(token: string): string {
  const t = token.trim();
  if (t.endsWith("'")) return t.slice(0, -1);
  if (t.endsWith('2')) return t;
  return `${t}'`;
}
