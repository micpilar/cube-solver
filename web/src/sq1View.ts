import * as THREE from 'three';
import { OrbitControls } from 'three/examples/jsm/controls/OrbitControls.js';
import type { PuzzleView } from './puzzleView';
import {
  canSlashSq1,
  decodeSq1State,
  isCornerPiece,
  parseSq1Alg,
  type Sq1State,
} from './sq1Moves';

const SLOT_ANGLE = Math.PI / 6;
const R_INNER = 0.17;
const R_OUTER = 1.56;
const LAYER_HEIGHT = 0.23;
const LAYER_GAP = 0.055;
const TOP_Y = LAYER_HEIGHT / 2 + LAYER_GAP / 2;
const BOTTOM_Y = -TOP_Y;

const PIECE_COLORS: Record<number, string> = {
  0: '#ff5d5d',
  1: '#ff8a8a',
  2: '#ff9f43',
  3: '#ffbe76',
  4: '#ffd93d',
  5: '#ffe98a',
  6: '#7bed9f',
  7: '#b8f2c8',
  8: '#74c0fc',
  9: '#4dabf7',
  10: '#9aa8ff',
  11: '#5c7cfa',
  12: '#d0bfff',
  13: '#9775fa',
  14: '#f0b6ff',
  15: '#da77f2',
};

interface PieceGroup extends THREE.Group {
  userData: {
    piece: number;
    layer: 'top' | 'bottom';
    startSlot: number;
    span: 1 | 2;
  };
}

interface ActiveAnimation {
  kind: 'twist' | 'slash';
  x: number;
  y: number;
  start: number;
  duration: number;
  topSpin: THREE.Group | null;
  bottomSpin: THREE.Group | null;
  slashSpin: THREE.Group | null;
  resolve: () => void;
}

function easeInOutCubic(t: number): number {
  return t < 0.5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) / 2;
}

function makeWedgeGeometry(spanSlots: 1 | 2): THREE.ExtrudeGeometry {
  const pad = 0.035;
  const phi0 = -Math.PI / 2 + pad;
  const phi1 = -Math.PI / 2 + spanSlots * SLOT_ANGLE - pad;
  const steps = 12;
  const shape = new THREE.Shape();
  shape.moveTo(R_INNER * Math.cos(phi0), R_INNER * Math.sin(phi0));
  for (let i = 1; i <= steps; i++) {
    const a = phi0 + ((phi1 - phi0) * i) / steps;
    shape.lineTo(R_INNER * Math.cos(a), R_INNER * Math.sin(a));
  }
  shape.lineTo(R_OUTER * Math.cos(phi1), R_OUTER * Math.sin(phi1));
  for (let i = steps - 1; i >= 0; i--) {
    const a = phi0 + ((phi1 - phi0) * i) / steps;
    shape.lineTo(R_OUTER * Math.cos(a), R_OUTER * Math.sin(a));
  }
  shape.lineTo(R_INNER * Math.cos(phi0), R_INNER * Math.sin(phi0));
  const geo = new THREE.ExtrudeGeometry(shape, {
    depth: LAYER_HEIGHT - 0.04,
    bevelEnabled: true,
    bevelThickness: 0.02,
    bevelSize: 0.025,
    bevelSegments: 2,
    curveSegments: 1,
  });
  geo.translate(0, 0, -(LAYER_HEIGHT - 0.04) / 2);
  geo.rotateX(-Math.PI / 2);
  return geo;
}

function placementOfPiece(state: Sq1State, piece: number): {
  layer: 'top' | 'bottom';
  startSlot: number;
  span: 1 | 2;
} | null {
  const corner = isCornerPiece(piece);
  if (corner) {
    for (let layer = 0; layer < 2; layer++) {
      const base = layer * 12;
      for (let i = 0; i < 12; i++) {
        if (state.slots[base + i] === piece && state.slots[base + ((i + 1) % 12)] === piece) {
          return { layer: layer === 0 ? 'top' : 'bottom', startSlot: i, span: 2 };
        }
      }
    }
    return null;
  }
  for (let i = 0; i < 24; i++) {
    if (state.slots[i] === piece) {
      return {
        layer: i < 12 ? 'top' : 'bottom',
        startSlot: i % 12,
        span: 1,
      };
    }
  }
  return null;
}

export class Square1View implements PuzzleView {
  private container: HTMLElement;
  private renderer: THREE.WebGLRenderer;
  private scene: THREE.Scene;
  private pieceRoot: THREE.Group;
  private camera: THREE.PerspectiveCamera;
  private controls: OrbitControls;
  private resizeObserver: ResizeObserver;
  private raf = 0;
  private state = '001223445667899abbcddeff1';
  private activeAnimation: ActiveAnimation | null = null;

  private wedgeGeos: Record<1 | 2, THREE.ExtrudeGeometry>;
  private sideMat: THREE.MeshStandardMaterial;
  private capMats = new Map<string, THREE.MeshStandardMaterial>();
  private coreMats: THREE.MeshStandardMaterial[] = [];
  private coreGeos: THREE.BufferGeometry[] = [];

  constructor(container: HTMLElement) {
    this.container = container;
    this.scene = new THREE.Scene();
    this.pieceRoot = new THREE.Group();
    this.scene.add(this.pieceRoot);

    const w = Math.max(container.clientWidth, 300);
    const h = Math.max(container.clientHeight, 300);
    this.camera = new THREE.PerspectiveCamera(38, w / h, 0.1, 100);
    this.camera.position.set(4.6, 4.9, 6.6);
    this.camera.lookAt(0, 0, 0);

    this.renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true, powerPreference: 'high-performance' });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    this.renderer.setSize(w, h, false);
    this.renderer.outputColorSpace = THREE.SRGBColorSpace;
    this.renderer.domElement.className = 'cube-canvas';
    this.renderer.domElement.setAttribute('aria-label', "Interactive 3D Square-1 puzzle");
    container.appendChild(this.renderer.domElement);

    this.controls = new OrbitControls(this.camera, this.renderer.domElement);
    this.controls.enableDamping = true;
    this.controls.dampingFactor = 0.08;
    this.controls.enablePan = false;
    this.controls.minDistance = 4.6;
    this.controls.maxDistance = 15;
    this.controls.rotateSpeed = 0.75;
    this.controls.zoomSpeed = 0.8;
    this.controls.target.set(0, 0, 0);

    this.scene.add(new THREE.AmbientLight(0xffffff, 1.45));
    const key = new THREE.DirectionalLight(0xffffff, 2.25);
    key.position.set(6, 9, 7);
    this.scene.add(key);
    const fill = new THREE.DirectionalLight(0x9db8ff, 1.05);
    fill.position.set(-7, -3, -5);
    this.scene.add(fill);
    const rim = new THREE.DirectionalLight(0xffffff, 0.7);
    rim.position.set(-4, 6, -7);
    this.scene.add(rim);

    this.wedgeGeos = { 1: makeWedgeGeometry(1), 2: makeWedgeGeometry(2) };
    this.sideMat = new THREE.MeshStandardMaterial({
      color: 0x0d1117,
      roughness: 0.46,
      metalness: 0.12,
    });
    this.buildCore();
    this.rebuildFromState();
    this.fitCamera(false);

    this.resizeObserver = new ResizeObserver(() => this.onResize());
    this.resizeObserver.observe(container);
    this.loop();
  }

  private buildCore(): void {
    const coreMat = new THREE.MeshStandardMaterial({ color: 0x202838, roughness: 0.38, metalness: 0.55 });
    const hubMat = new THREE.MeshStandardMaterial({ color: 0x4b5563, roughness: 0.32, metalness: 0.65 });
    const hubGeo = new THREE.CylinderGeometry(0.17, 0.17, 0.54, 32);
    const bandGeo = new THREE.CylinderGeometry(0.185, 0.185, 0.055, 32);
    const capGeo = new THREE.CylinderGeometry(0.095, 0.095, 0.565, 24);
    this.coreGeos.push(hubGeo, bandGeo, capGeo);
    this.coreMats.push(coreMat, hubMat);
    const hub = new THREE.Mesh(hubGeo, coreMat);
    const band = new THREE.Mesh(bandGeo, hubMat);
    const cap = new THREE.Mesh(capGeo, hubMat);
    this.scene.add(hub, band, cap);
  }

  private capMaterial(piece: number, layer: 'top' | 'bottom'): THREE.MeshStandardMaterial {
    const key = `${piece}-${layer}`;
    let mat = this.capMats.get(key);
    if (mat) return mat;
    const color = new THREE.Color(PIECE_COLORS[piece] ?? '#cbd5e1');
    if (layer === 'bottom') color.multiplyScalar(0.78);
    mat = new THREE.MeshStandardMaterial({
      color,
      roughness: 0.34,
      metalness: 0.04,
      side: THREE.FrontSide,
    });
    this.capMats.set(key, mat);
    return mat;
  }

  private rebuildFromState(): void {
    for (const child of [...this.pieceRoot.children]) this.pieceRoot.remove(child);
    let state: Sq1State;
    try {
      state = decodeSq1State(this.state);
    } catch {
      return;
    }
    for (let piece = 0; piece < 16; piece++) {
      const placed = placementOfPiece(state, piece);
      if (!placed) continue;
      const group = new THREE.Group() as PieceGroup;
      group.userData = { piece, ...placed };
      group.position.y = placed.layer === 'top' ? TOP_Y : BOTTOM_Y;
      const mesh = new THREE.Mesh(this.wedgeGeos[placed.span], [
        this.capMaterial(piece, placed.layer),
        this.sideMat,
      ]);
      // Top slots increase in angle around +Y; bottom slots are mirrored so
      // that `/` is a physical 180-degree turn around the horizontal X axis.
      if (placed.layer === 'top') {
        mesh.rotation.y = placed.startSlot * SLOT_ANGLE;
      } else {
        mesh.rotation.y = -(placed.startSlot + placed.span) * SLOT_ANGLE;
      }
      group.add(mesh);
      this.pieceRoot.add(group);
    }
  }

  setState(state: string): void {
    if (this.activeAnimation) this.finishAnimation();
    this.state = state;
    this.rebuildFromState();
  }

  getState(): string {
    return this.state;
  }

  setPaintMode(_enabled: boolean): void {
    // Painting is a 3x3 input aid; Square-1 state input is canonical text or WCA scramble.
  }

  setPaintColor(_letter: string): void {
    // No paint palette on the Square-1 view.
  }

  isAnimating(): boolean {
    return this.activeAnimation !== null;
  }

  animateMove(token: string, durationMs: number): Promise<void> {
    if (this.activeAnimation) {
      return Promise.reject(new Error('A Square-1 move animation is already running'));
    }
    let moves: string[];
    try {
      moves = parseSq1Alg(token);
    } catch (err) {
      return Promise.reject(err instanceof Error ? err : new Error(String(err)));
    }
    if (moves.length !== 1) return Promise.reject(new Error('Expected one Square-1 move token'));
    const move = moves[0];
    let parsed: Sq1State;
    try {
      parsed = decodeSq1State(this.state);
    } catch (err) {
      return Promise.reject(err instanceof Error ? err : new Error(String(err)));
    }

    if (move === '/') {
      if (!canSlashSq1(parsed.slots)) {
        return Promise.reject(new Error('Illegal Square-1 slash: a corner piece crosses the cut'));
      }
      const slashSpin = new THREE.Group();
      this.pieceRoot.add(slashSpin);
      const affected = new Set<number>();
      for (let i = 6; i < 12; i++) affected.add(parsed.slots[i]);
      for (let i = 12; i < 18; i++) affected.add(parsed.slots[i]);
      for (const child of [...this.pieceRoot.children]) {
        if (child === slashSpin) continue;
        const piece = (child as PieceGroup).userData?.piece;
        if (typeof piece === 'number' && affected.has(piece)) {
          slashSpin.attach(child);
        }
      }
      return new Promise<void>((resolve) => {
        this.activeAnimation = {
          kind: 'slash',
          x: 0,
          y: 0,
          start: performance.now(),
          duration: Math.max(durationMs * 1.25, 1),
          topSpin: null,
          bottomSpin: null,
          slashSpin,
          resolve,
        };
      });
    }

    const m = /^\((-?\d+),(-?\d+)\)$/.exec(move);
    if (!m) return Promise.reject(new Error('Invalid Square-1 twist token'));
    const x = Number(m[1]);
    const y = Number(m[2]);
    const topSpin = new THREE.Group();
    const bottomSpin = new THREE.Group();
    this.pieceRoot.add(topSpin, bottomSpin);
    for (const child of [...this.pieceRoot.children]) {
      if (child === topSpin || child === bottomSpin) continue;
      const layer = (child as PieceGroup).userData?.layer;
      if (layer === 'top') topSpin.attach(child);
      else if (layer === 'bottom') bottomSpin.attach(child);
    }
    return new Promise<void>((resolve) => {
      this.activeAnimation = {
        kind: 'twist',
        x,
        y,
        start: performance.now(),
        duration: Math.max(durationMs, 1),
        topSpin,
        bottomSpin,
        slashSpin: null,
        resolve,
      };
    });
  }

  private finishAnimation(): void {
    const anim = this.activeAnimation;
    if (!anim) return;
    this.activeAnimation = null;
    anim.topSpin?.removeFromParent();
    anim.bottomSpin?.removeFromParent();
    anim.slashSpin?.removeFromParent();
    this.rebuildFromState();
    anim.resolve();
  }

  cancelAnimation(): void {
    if (this.activeAnimation) this.finishAnimation();
  }

  private fitCamera(resetDirection: boolean): void {
    const w = Math.max(this.container.clientWidth, 1);
    const h = Math.max(this.container.clientHeight, 1);
    const aspect = w / h;
    if (resetDirection) this.camera.position.set(4.6, 4.9, 6.6);
    const dir = this.camera.position.clone().normalize();
    const dist = aspect < 0.85 ? 11.8 : aspect < 1.15 ? 10.4 : 9.2;
    this.camera.position.copy(dir.multiplyScalar(dist));
    this.camera.lookAt(0, 0, 0);
    this.controls.update();
  }

  resetView(): void {
    this.fitCamera(true);
    this.controls.target.set(0, 0, 0);
    this.controls.update();
  }

  private onResize(): void {
    const w = Math.max(this.container.clientWidth, 1);
    const h = Math.max(this.container.clientHeight, 1);
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
    this.renderer.setSize(w, h, false);
    const dir = this.camera.position.clone().normalize();
    const target = w / h < 0.85 ? 11.8 : w / h < 1.15 ? 10.4 : 9.2;
    const current = this.camera.position.length();
    if (Math.abs(current - target) > 1.5) this.camera.position.copy(dir.multiplyScalar(target));
    this.controls.update();
  }

  private loop = (): void => {
    this.raf = requestAnimationFrame(this.loop);
    const anim = this.activeAnimation;
    if (anim) {
      const t = Math.min(1, (performance.now() - anim.start) / anim.duration);
      const eased = easeInOutCubic(t);
      if (anim.kind === 'slash' && anim.slashSpin) {
        anim.slashSpin.rotation.x = Math.PI * eased;
      } else if (anim.kind === 'twist') {
        if (anim.topSpin) anim.topSpin.rotation.y = anim.x * SLOT_ANGLE * eased;
        if (anim.bottomSpin) anim.bottomSpin.rotation.y = -anim.y * SLOT_ANGLE * eased;
      }
    }
    this.controls.update();
    this.renderer.render(this.scene, this.camera);
    if (anim && (performance.now() - anim.start) / anim.duration >= 1) {
      this.finishAnimation();
    }
  };

  dispose(): void {
    cancelAnimationFrame(this.raf);
    this.cancelAnimation();
    this.resizeObserver.disconnect();
    this.controls.dispose();
    this.wedgeGeos[1].dispose();
    this.wedgeGeos[2].dispose();
    this.sideMat.dispose();
    this.capMats.forEach((m) => m.dispose());
    this.coreGeos.forEach((g) => g.dispose());
    this.coreMats.forEach((m) => m.dispose());
    this.renderer.dispose();
    this.renderer.domElement.remove();
  }
}
