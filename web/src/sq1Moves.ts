// Lightweight Square-1 move engine used by the 3D view and solution playback.
// The WASM core remains the solving and verification authority; this module
// mirrors the canonical 25-character slot state and WCA `(x,y)/` notation.

export const SOLVED_SQ1_STATE = '001223445667899abbcddeff1';

const SLOT_NAMES = '0123456789abcdef';

function norm12(n: number): number {
  const v = Math.trunc(n) % 12;
  return v < 0 ? v + 12 : v;
}

function display12(n: number): number {
  const v = norm12(n);
  return v > 6 ? v - 12 : v;
}

export interface Sq1State {
  slots: number[];
  slice: boolean;
}

export function decodeSq1State(text: string): Sq1State {
  const compact = text.replace(/\s+/g, '');
  if (compact.length !== 25) throw new Error('Square-1 state must be 25 characters');
  if (compact[24] !== '0' && compact[24] !== '1') {
    throw new Error('Square-1 slice bit must be 0 or 1');
  }
  const slots: number[] = [];
  for (let i = 0; i < 24; i++) {
    const v = Number.parseInt(compact[i], 16);
    if (!Number.isInteger(v) || v < 0 || v > 15) throw new Error('Invalid Square-1 slot digit');
    slots.push(v);
  }
  return { slots, slice: compact[24] === '1' };
}

export function encodeSq1State(state: Sq1State): string {
  let out = '';
  for (const v of state.slots) out += SLOT_NAMES[v & 0xf];
  return out + (state.slice ? '1' : '0');
}

export function isCornerPiece(piece: number): boolean {
  if (piece < 0 || piece >= 16) return false;
  return piece < 8 ? piece % 2 === 0 : piece % 2 === 1;
}

export function canSlashSq1(slots: readonly number[]): boolean {
  return slots[0] !== slots[11] && slots[5] !== slots[6] &&
         slots[12] !== slots[23] && slots[17] !== slots[18];
}

/** Parses WCA `(x,y)/` notation into normalized move tokens. */
export function parseSq1Alg(alg: string): string[] {
  const tokens: string[] = [];
  let i = 0;
  while (i < alg.length) {
    const ch = alg[i];
    if (/\s/.test(ch)) {
      i++;
      continue;
    }
    if (ch === '/') {
      tokens.push('/');
      i++;
      continue;
    }
    if (ch === '(') {
      const close = alg.indexOf(')', i + 1);
      if (close < 0) throw new Error('Unclosed Square-1 twist');
      const parts = alg.slice(i + 1, close).split(',');
      if (parts.length !== 2) throw new Error('Square-1 twist must be (x,y)');
      const x = Number(parts[0].trim());
      const y = Number(parts[1].trim());
      if (!Number.isInteger(x) || !Number.isInteger(y)) {
        throw new Error('Square-1 twist values must be integers');
      }
      const dx = display12(x);
      const dy = display12(y);
      if (dx !== 0 || dy !== 0) tokens.push(`(${dx},${dy})`);
      i = close + 1;
      continue;
    }
    throw new Error(`Unexpected character '${ch}' in Square-1 notation`);
  }
  return tokens;
}

export function applySq1Token(stateText: string, token: string): string {
  const state = decodeSq1State(stateText);
  if (token === '/') {
    if (!canSlashSq1(state.slots)) {
      throw new Error('Illegal Square-1 slash: a corner piece crosses the cut');
    }
    const topRight = state.slots.slice(6, 12);
    const bottomLeft = state.slots.slice(12, 18);
    for (let i = 0; i < 6; i++) {
      state.slots[6 + i] = bottomLeft[i];
      state.slots[12 + i] = topRight[i];
    }
    state.slice = !state.slice;
    return encodeSq1State(state);
  }
  const moves = parseSq1Alg(token);
  if (moves.length !== 1 || moves[0] === '/') {
    throw new Error('Invalid Square-1 twist token');
  }
  const m = /^\((-?\d+),(-?\d+)\)$/.exec(moves[0]);
  if (!m) throw new Error('Invalid Square-1 twist token');
  const x = norm12(Number(m[1]));
  const y = norm12(Number(m[2]));
  if (x !== 0) {
    const top = state.slots.slice(0, 12);
    for (let i = 0; i < 12; i++) state.slots[i] = top[(i - x + 12) % 12];
  }
  if (y !== 0) {
    const bot = state.slots.slice(12, 24);
    for (let i = 0; i < 12; i++) state.slots[12 + i] = bot[(i - y + 12) % 12];
  }
  return encodeSq1State(state);
}

export function countSq1Tokens(text: string): number {
  try {
    return parseSq1Alg(text).length;
  } catch {
    return text.split(/\s+/).filter(Boolean).length;
  }
}
