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
