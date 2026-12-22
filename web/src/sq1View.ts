import * as THREE from 'three';
import { OrbitControls } from 'three/examples/jsm/controls/OrbitControls.js';
import { RoomEnvironment } from 'three/examples/jsm/environments/RoomEnvironment.js';
import type { PuzzleView } from './puzzleView';
import {
  canSlashSq1,
  decodeSq1State,
  isCornerPiece,
  parseSq1Alg,
  type Sq1State,
} from './sq1Moves';

const SLOT_ANGLE = Math.PI / 6;
const CUBE_HALF = 1;
const LAYER_HEIGHT = 0.64;
const LAYER_GAP = 0.02;
const BODY_BEVEL = 0.006;
// The middle layer sits at y=0, so the outer layers are one full layer plus
// the gap and bevel overhang away from the centre.
const LAYER_CENTER = LAYER_HEIGHT + LAYER_GAP + 2 * BODY_BEVEL;
// The Square-1 is shown in the standard scrambling hold: white on the bottom,
// the slice plane vertical and edge-on, with the fixed half on the left and the
// movable half on the right. The orange face sits on the fixed left half, so
// its small edge pieces stay put while the right half flips.
//
// Shape coordinates are mapped to world space by (x, y) -> (x, 0, -y), so a
// shape angle of -theta points at world azimuth +theta. Top slot indices advance
// toward decreasing shape angles; bottom slot indices advance toward increasing
// shape angles. Slot 0 starts at -45 degrees (top) and -15 degrees (bottom), so
// the 60-degree corner pieces sit on the cube corners and the 30-degree edge
// pieces sit on the face midpoints in the solved state.
const TOP_SLOT0_START = -Math.PI / 4;
const BOTTOM_SLOT0_START = -Math.PI / 12;
// The vertical slice plane runs through opposite side faces, tilted 15 degrees
// from a face plane. Its horizontal normal is the horizontal axis the moving
// half turns around during a slash; the moving half is centred on that axis.
const SLASH_AXIS_ANGLE = (5 * Math.PI) / 12;
const SLASH_AXIS = new THREE.Vector3(
  Math.cos(SLASH_AXIS_ANGLE),
  0,
  -Math.sin(SLASH_AXIS_ANGLE),
).normalize();
const INNER_RADIUS = 0.185;
const BODY_ANGLE_PAD = 0.018;
const MIDDLE_CUT_PAD = 0.012;
// The middle layer is split by the same vertical slice plane as the slash,
// which cuts opposite side faces 15 degrees off their centres. The fixed half
// owns the full orange front face; the movable half owns the full red back face.
const MIDDLE_CUT_ANGLE = (11 * Math.PI) / 12;
const MIDDLE_CUT_OPPOSITE = MIDDLE_CUT_ANGLE + Math.PI;
const STICKER_ANGLE_PAD = 0.034;
const BODY_EDGE_INSET = 0.008;
const STICKER_EDGE_INSET = 0.047;
const STICKER_INNER_GAP = 0.042;
const CAP_LIFT = BODY_BEVEL + 0.0025;
const SIDE_STICKER_OFFSET = BODY_BEVEL + 0.0012;
const SIDE_STICKER_MARGIN = 0.042;
const SIDE_STICKER_HEIGHT = LAYER_HEIGHT - 0.085;
const CUBE_TOTAL_HALF = LAYER_CENTER + LAYER_HEIGHT / 2 + BODY_BEVEL;
const Y_AXIS = new THREE.Vector3(0, 1, 0);
const DEFAULT_CAMERA_DIR = new THREE.Vector3(5.8, 5.0, 5.8).normalize();
const SOLVED_STATE = decodeSq1State('001223445667899abbcddeff1');

const COLORS = {
  top: '#f2f4f9',
  bottom: '#ffc21a',
  red: '#e0263a',
  orange: '#f5821f',
  green: '#159957',
  blue: '#1f5fef',
};

type Layer = 'top' | 'bottom';

interface Placement {
  layer: Layer;
  startSlot: number;
  span: 1 | 2;
}

interface PieceGroup extends THREE.Group {
  userData: {
    piece: number;
    layer: Layer;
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

function pieceAngles(
  layer: Layer,
  startSlot: number,
  span: 1 | 2,
): { start: number; end: number } {
  if (layer === 'top') {
    // Top slot indices advance opposite to shape angle, so a piece occupies
    // the arc ending at the end of its first slot.
    const end = TOP_SLOT0_START - startSlot * SLOT_ANGLE + SLOT_ANGLE;
    return { start: end - span * SLOT_ANGLE, end };
  }
  const start = BOTTOM_SLOT0_START + startSlot * SLOT_ANGLE;
  return { start, end: start + span * SLOT_ANGLE };
}

function placementOfPiece(state: Sq1State, piece: number): Placement | null {
  const corner = isCornerPiece(piece);
  if (corner) {
    for (let layer = 0; layer < 2; layer++) {
      const base = layer * 12;
      for (let i = 0; i < 12; i++) {
        if (
          state.slots[base + i] === piece &&
          state.slots[base + ((i + 1) % 12)] === piece
        ) {
          return {
            layer: layer === 0 ? 'top' : 'bottom',
            startSlot: i,
            span: 2,
          };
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

const HOME: Placement[] = [];
for (let piece = 0; piece < 16; piece++) {
  const placed = placementOfPiece(SOLVED_STATE, piece);
  if (placed) HOME[piece] = placed;
}

/**
 * Intersects a ray at `angle` (in the XY shape plane) with the square whose
 * half-size is `half`. The resulting polygon is the actual Square-1 piece
 * cross-section: square outer edges for corners/edges, not a circular disc.
 */
function squareBoundaryPoint(angle: number, half: number): THREE.Vector2 {
  const c = Math.cos(angle);
  const s = Math.sin(angle);
  const tx = Math.abs(c) < 1e-9 ? Infinity : half / Math.abs(c);
  const ty = Math.abs(s) < 1e-9 ? Infinity : half / Math.abs(s);
  const t = Math.min(tx, ty);
  return new THREE.Vector2(c * t, s * t);
}

interface PieceShape {
  shape: THREE.Shape;
  outer: THREE.Vector2[];
}

function makePieceShape(
  startAngle: number,
  endAngle: number,
  half: number,
  innerRadius: number,
): PieceShape {
  const outer: THREE.Vector2[] = [squareBoundaryPoint(startAngle, half)];
  for (let k = -4; k <= 4; k++) {
    const corner = Math.PI / 4 + (k * Math.PI) / 2;
    if (corner > startAngle + 1e-5 && corner < endAngle - 1e-5) {
      outer.push(squareBoundaryPoint(corner, half));
    }
  }
  outer.push(squareBoundaryPoint(endAngle, half));

  const shape = new THREE.Shape();
  shape.moveTo(
    innerRadius * Math.cos(startAngle),
    innerRadius * Math.sin(startAngle),
  );
  for (const point of outer) shape.lineTo(point.x, point.y);

  const arcSteps = Math.max(2, Math.ceil((endAngle - startAngle) / (Math.PI / 18)));
  for (let i = arcSteps; i >= 1; i--) {
    const angle = startAngle + ((endAngle - startAngle) * i) / arcSteps;
    shape.lineTo(innerRadius * Math.cos(angle), innerRadius * Math.sin(angle));
  }
  shape.closePath();
  return { shape, outer };
}

function roundedRectGeometry(width: number, height: number, radius: number): THREE.ShapeGeometry {
  const w = Math.max(width, 0.001) / 2;
  const h = Math.max(height, 0.001) / 2;
  const r = Math.max(0, Math.min(radius, Math.min(w, h)));
  const shape = new THREE.Shape();
  shape.moveTo(-w + r, -h);
  shape.lineTo(w - r, -h);
  shape.quadraticCurveTo(w, -h, w, -h + r);
  shape.lineTo(w, h - r);
  shape.quadraticCurveTo(w, h, w - r, h);
  shape.lineTo(-w + r, h);
  shape.quadraticCurveTo(-w, h, -w, h - r);
  shape.lineTo(-w, -h + r);
  shape.quadraticCurveTo(-w, -h, -w + r, -h);
  shape.closePath();
  return new THREE.ShapeGeometry(shape, 4);
}

function sideColor(normal: THREE.Vector3): string {
  if (normal.x > 0.5) return COLORS.blue;
  if (normal.x < -0.5) return COLORS.green;
  if (normal.z > 0.5) return COLORS.orange;
  return COLORS.red;
}

export class Square1View implements PuzzleView {
  private container: HTMLElement;
  private renderer: THREE.WebGLRenderer;
  private scene: THREE.Scene;
  private pieceRoot: THREE.Group;
  private pieces: PieceGroup[] = [];
  private middleFixed: THREE.Group | null = null;
  private middleMovable: THREE.Group | null = null;
  private camera: THREE.PerspectiveCamera;
  private controls: OrbitControls;
  private resizeObserver: ResizeObserver;
  private raf = 0;
  private state = '001223445667899abbcddeff1';
  private activeAnimation: ActiveAnimation | null = null;
  private environment: THREE.Texture | null = null;

  private geometries: THREE.BufferGeometry[] = [];
  private materials: THREE.Material[] = [];
  private bodyMaterial!: THREE.MeshPhysicalMaterial;
  private topStickerMaterial!: THREE.MeshPhysicalMaterial;
  private bottomStickerMaterial!: THREE.MeshPhysicalMaterial;
  private sideMaterials = new Map<string, THREE.MeshPhysicalMaterial>();

  constructor(container: HTMLElement) {
    this.container = container;
    this.scene = new THREE.Scene();
    this.pieceRoot = new THREE.Group();
    this.scene.add(this.pieceRoot);

    const w = Math.max(container.clientWidth, 300);
    const h = Math.max(container.clientHeight, 300);
    this.camera = new THREE.PerspectiveCamera(34, w / h, 0.1, 100);
    this.camera.position.copy(DEFAULT_CAMERA_DIR);

    this.renderer = new THREE.WebGLRenderer({
      antialias: true,
      alpha: true,
      powerPreference: 'high-performance',
    });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    this.renderer.setSize(w, h, false);
    this.renderer.outputColorSpace = THREE.SRGBColorSpace;
    this.renderer.toneMapping = THREE.NeutralToneMapping;
    this.renderer.toneMappingExposure = 1.02;
    this.renderer.shadowMap.enabled = true;
    this.renderer.shadowMap.type = THREE.PCFSoftShadowMap;
    this.renderer.domElement.className = 'cube-canvas';
    this.renderer.domElement.setAttribute(
      'aria-label',
      'Interactive 3D Square-1 puzzle',
    );
    container.appendChild(this.renderer.domElement);

    this.controls = new OrbitControls(this.camera, this.renderer.domElement);
    this.controls.enableDamping = true;
    this.controls.dampingFactor = 0.075;
    this.controls.enablePan = false;
    this.controls.minDistance = 4.2;
    this.controls.maxDistance = 20;
    this.controls.rotateSpeed = 0.68;
    this.controls.zoomSpeed = 0.9;
    this.controls.minPolarAngle = 0.06;
    this.controls.maxPolarAngle = Math.PI - 0.06;
    this.controls.target.set(0, 0, 0);

    this.setupEnvironment();
    this.setupMaterials();
    this.buildPieces();
    this.buildMiddleLayer();
    this.buildCore();
    this.updatePieceTransforms();
    this.fitCamera(false);

    this.resizeObserver = new ResizeObserver(() => this.onResize());
    this.resizeObserver.observe(container);
    this.loop();
  }

  private setupEnvironment(): void {
    const pmrem = new THREE.PMREMGenerator(this.renderer);
    const room = new RoomEnvironment();
    this.environment = pmrem.fromScene(room, 0.04).texture;
    this.scene.environment = this.environment;
    this.scene.environmentIntensity = 0.52;
    pmrem.dispose();
    room.traverse((object) => {
      const mesh = object as THREE.Mesh;
      if (!mesh.isMesh) return;
      mesh.geometry.dispose();
      const mats = Array.isArray(mesh.material) ? mesh.material : [mesh.material];
      for (const mat of mats) mat.dispose();
    });

    this.scene.add(new THREE.HemisphereLight(0xdfe9ff, 0x7d705c, 0.7));
    this.scene.add(new THREE.AmbientLight(0xffffff, 0.14));

    const key = new THREE.DirectionalLight(0xffffff, 2.35);
    key.position.set(5.4, 8.6, 6.2);
    key.castShadow = true;
    key.shadow.mapSize.set(1024, 1024);
    key.shadow.camera.left = -3.6;
    key.shadow.camera.right = 3.6;
    key.shadow.camera.top = 3.6;
    key.shadow.camera.bottom = -3.6;
    key.shadow.camera.near = 1;
    key.shadow.camera.far = 20;
    key.shadow.bias = -0.0004;
    key.shadow.normalBias = 0.018;
    this.scene.add(key);

    const fill = new THREE.DirectionalLight(0xdbe7ff, 0.85);
    fill.position.set(-6.5, -2.8, -4.5);
    this.scene.add(fill);

    const underFill = new THREE.DirectionalLight(0xfff2d2, 1.35);
    underFill.position.set(3.2, -7.5, 5.2);
    this.scene.add(underFill);

    const rim = new THREE.DirectionalLight(0xffffff, 1.1);
    rim.position.set(-3.5, 5.5, -7.5);
    this.scene.add(rim);

    const shadowGeo = new THREE.PlaneGeometry(8, 8);
    const shadowMat = new THREE.ShadowMaterial({
      color: 0x000000,
      opacity: 0.32,
      transparent: true,
    });
    this.geometries.push(shadowGeo);
    this.materials.push(shadowMat);
    const shadow = new THREE.Mesh(shadowGeo, shadowMat);
    shadow.rotation.x = -Math.PI / 2;
    shadow.position.y = -CUBE_TOTAL_HALF - 0.08;
    shadow.receiveShadow = true;
    this.scene.add(shadow);
  }

  private setupMaterials(): void {
    this.bodyMaterial = this.trackMaterial(
      new THREE.MeshPhysicalMaterial({
        color: 0x06080b,
        roughness: 0.68,
        metalness: 0.02,
        clearcoat: 0.05,
        clearcoatRoughness: 0.55,
        envMapIntensity: 0.22,
      }),
    );
    this.topStickerMaterial = this.trackMaterial(
      new THREE.MeshPhysicalMaterial({
        color: COLORS.top,
        roughness: 0.46,
        metalness: 0,
        specularIntensity: 0.35,
        clearcoat: 0.04,
        clearcoatRoughness: 0.45,
        side: THREE.DoubleSide,
      }),
    );
    this.bottomStickerMaterial = this.trackMaterial(
      new THREE.MeshPhysicalMaterial({
        color: COLORS.bottom,
        roughness: 0.46,
        metalness: 0,
        specularIntensity: 0.35,
        clearcoat: 0.04,
        clearcoatRoughness: 0.45,
        side: THREE.DoubleSide,
      }),
    );
  }

  private trackMaterial<T extends THREE.Material>(material: T): T {
    this.materials.push(material);
    return material;
  }

  private trackGeometry<T extends THREE.BufferGeometry>(geometry: T): T {
    this.geometries.push(geometry);
    return geometry;
  }

  private sideMaterial(color: string): THREE.MeshPhysicalMaterial {
    let material = this.sideMaterials.get(color);
    if (material) return material;
    material = this.trackMaterial(
      new THREE.MeshPhysicalMaterial({
        color,
        roughness: 0.46,
        metalness: 0,
        specularIntensity: 0.35,
        clearcoat: 0.04,
        clearcoatRoughness: 0.45,
      }),
    );
    this.sideMaterials.set(color, material);
    return material;
  }

  private createPieceGroup(
    body: PieceShape,
    cap: PieceShape | null,
    capMaterial: THREE.Material | null,
    capY: number,
  ): THREE.Group {
    const group = new THREE.Group();
    const bodyGeometry = this.trackGeometry(
      new THREE.ExtrudeGeometry(body.shape, {
        depth: LAYER_HEIGHT,
        bevelEnabled: true,
        bevelThickness: BODY_BEVEL,
        bevelSize: BODY_BEVEL,
        bevelSegments: 2,
        curveSegments: 2,
        steps: 1,
      }),
    );
    bodyGeometry.translate(0, 0, -LAYER_HEIGHT / 2);
    bodyGeometry.rotateX(-Math.PI / 2);
    const bodyMesh = new THREE.Mesh(bodyGeometry, this.bodyMaterial);
    bodyMesh.castShadow = true;
    bodyMesh.receiveShadow = true;
    group.add(bodyMesh);

    if (cap && capMaterial) {
      const capGeometry = this.trackGeometry(new THREE.ShapeGeometry(cap.shape, 2));
      const capMesh = new THREE.Mesh(capGeometry, capMaterial);
      capMesh.rotation.x = -Math.PI / 2;
      capMesh.position.y = capY;
      capMesh.receiveShadow = true;
      group.add(capMesh);
    }

    for (let i = 0; i < body.outer.length - 1; i++) {
      const a = body.outer[i];
      const b = body.outer[i + 1];
      if (!a || !b) continue;
      const aw = new THREE.Vector3(a.x, 0, -a.y);
      const bw = new THREE.Vector3(b.x, 0, -b.y);
      const length = aw.distanceTo(bw);
      if (length < 0.03) continue;

      let normal: THREE.Vector3;
      if (Math.abs(a.x - b.x) < 1e-4) {
        normal = new THREE.Vector3(Math.sign(a.x), 0, 0);
      } else {
        normal = new THREE.Vector3(0, 0, -Math.sign(a.y));
      }

      const direction = bw.clone().sub(aw).normalize();
      const up = normal.clone().cross(direction);
      if (up.y < 0) {
        direction.negate();
        up.copy(normal).cross(direction);
      }
      up.normalize();

      const stickerGeometry = this.trackGeometry(
        roundedRectGeometry(
          length - SIDE_STICKER_MARGIN * 2,
          SIDE_STICKER_HEIGHT,
          0.035,
        ),
      );
      const sticker = new THREE.Mesh(
        stickerGeometry,
        this.sideMaterial(sideColor(normal)),
      );
      sticker.receiveShadow = true;
      sticker.quaternion.setFromRotationMatrix(
        new THREE.Matrix4().makeBasis(direction, up, normal),
      );
      sticker.position.set(
        (aw.x + bw.x) / 2 + normal.x * SIDE_STICKER_OFFSET,
        0,
        (aw.z + bw.z) / 2 + normal.z * SIDE_STICKER_OFFSET,
      );
      group.add(sticker);
    }

    return group;
  }

  private buildPieces(): void {
    for (let piece = 0; piece < 16; piece++) {
      const home = HOME[piece];
      if (!home) continue;
      const { start, end } = pieceAngles(home.layer, home.startSlot, home.span);
      const group = this.createPieceGroup(
        makePieceShape(
          start + BODY_ANGLE_PAD,
          end - BODY_ANGLE_PAD,
          CUBE_HALF - BODY_EDGE_INSET,
          INNER_RADIUS,
        ),
        makePieceShape(
          start + STICKER_ANGLE_PAD,
          end - STICKER_ANGLE_PAD,
          CUBE_HALF - STICKER_EDGE_INSET,
          INNER_RADIUS + STICKER_INNER_GAP,
        ),
        home.layer === 'top' ? this.topStickerMaterial : this.bottomStickerMaterial,
        (home.layer === 'top' ? -1 : 1) * (LAYER_HEIGHT / 2 + CAP_LIFT),
      ) as PieceGroup;
      group.userData = {
        piece,
        layer: home.layer,
        startSlot: home.startSlot,
        span: home.span,
      };
      this.pieces[piece] = group;
      this.pieceRoot.add(group);
    }
  }

  private buildMiddleLayer(): void {
    const half = CUBE_HALF - BODY_EDGE_INSET;
    const fixedBody = makePieceShape(
      MIDDLE_CUT_ANGLE + MIDDLE_CUT_PAD,
      MIDDLE_CUT_OPPOSITE - MIDDLE_CUT_PAD,
      half,
      INNER_RADIUS,
    );
    const movableBody = makePieceShape(
      MIDDLE_CUT_OPPOSITE + MIDDLE_CUT_PAD,
      MIDDLE_CUT_ANGLE + Math.PI * 2 - MIDDLE_CUT_PAD,
      half,
      INNER_RADIUS,
    );
    this.middleFixed = this.createPieceGroup(fixedBody, null, null, 0);
    this.middleMovable = this.createPieceGroup(movableBody, null, null, 0);
    this.pieceRoot.add(this.middleFixed, this.middleMovable);
  }

  private buildCore(): void {
    const hubMaterial = this.trackMaterial(
      new THREE.MeshStandardMaterial({
        color: 0x171b23,
        roughness: 0.3,
        metalness: 0.72,
      }),
    );
    const hubGeometry = this.trackGeometry(
      new THREE.CylinderGeometry(0.172, 0.172, CUBE_TOTAL_HALF * 2 - 0.02, 40),
    );
    const hub = new THREE.Mesh(hubGeometry, hubMaterial);
    hub.castShadow = true;
    hub.receiveShadow = true;
    this.scene.add(hub);

    const screwMaterial = this.trackMaterial(
      new THREE.MeshStandardMaterial({
        color: 0xa9b3c2,
        roughness: 0.24,
        metalness: 0.9,
      }),
    );
    const screwGeometry = this.trackGeometry(
      new THREE.CylinderGeometry(0.054, 0.054, CUBE_TOTAL_HALF * 2 - 0.006, 24),
    );
    const screw = new THREE.Mesh(screwGeometry, screwMaterial);
    screw.castShadow = true;
    this.scene.add(screw);
  }

  private updatePieceTransforms(): void {
    let state: Sq1State;
    try {
      state = decodeSq1State(this.state);
    } catch {
      return;
    }
    for (let piece = 0; piece < 16; piece++) {
      const group = this.pieces[piece];
      if (!group) continue;
      const placed = placementOfPiece(state, piece);
      if (!placed) {
        group.visible = false;
        continue;
      }
      group.visible = true;
      group.userData.layer = placed.layer;
      group.userData.startSlot = placed.startSlot;
      group.userData.span = placed.span;

      const home = HOME[piece];
      if (!home) continue;
      const homeAngles = pieceAngles(home.layer, home.startSlot, home.span);
      const currentAngles = pieceAngles(placed.layer, placed.startSlot, placed.span);
      if (placed.layer === home.layer) {
        const angle = currentAngles.start - homeAngles.start;
        group.quaternion.setFromAxisAngle(Y_AXIS, angle);
      } else {
        // Flipping between layers is a half-turn about the horizontal axis
        // that carries the home arc onto the current arc.
        const bisector = (homeAngles.start + currentAngles.end) / 2;
        const axis = new THREE.Vector3(
          Math.cos(bisector),
          0,
          -Math.sin(bisector),
        );
        group.quaternion.setFromAxisAngle(axis, Math.PI);
      }
      group.position.set(
        0,
        placed.layer === 'top' ? -LAYER_CENTER : LAYER_CENTER,
        0,
      );
    }

    if (this.middleFixed && this.middleMovable) {
      this.middleFixed.position.set(0, 0, 0);
      this.middleFixed.quaternion.identity();
      this.middleMovable.position.set(0, 0, 0);
      this.middleMovable.quaternion.identity();
      if (!state.slice) {
        // A slash inverts the movable middle piece; two slashes restore it.
        this.middleMovable.quaternion.setFromAxisAngle(SLASH_AXIS, Math.PI);
      }
    }
  }

  setState(state: string): void {
    if (this.activeAnimation) this.finishAnimation();
    this.state = state;
    this.updatePieceTransforms();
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
      for (const group of this.pieces) {
        if (group.visible && affected.has(group.userData.piece)) {
          slashSpin.attach(group);
        }
      }
      if (this.middleMovable) slashSpin.attach(this.middleMovable);
      return new Promise<void>((resolve) => {
        this.activeAnimation = {
          kind: 'slash',
          x: 0,
          y: 0,
          start: performance.now(),
          duration: Math.max(durationMs * 1.3, 1),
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
    for (const group of this.pieces) {
      if (!group.visible) continue;
      if (group.userData.layer === 'top') topSpin.attach(group);
      else bottomSpin.attach(group);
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
    for (const spin of [anim.topSpin, anim.bottomSpin, anim.slashSpin]) {
      if (!spin) continue;
      for (const child of [...spin.children]) this.pieceRoot.attach(child);
      spin.removeFromParent();
    }
    this.updatePieceTransforms();
    anim.resolve();
  }

  cancelAnimation(): void {
    if (this.activeAnimation) this.finishAnimation();
  }

  private cameraDistance(aspect: number): number {
    const radius = 1.78;
    const vFov = THREE.MathUtils.degToRad(this.camera.fov);
    const hFov = 2 * Math.atan(Math.tan(vFov / 2) * Math.max(aspect, 0.1));
    const fit = Math.min(vFov, hFov);
    return (radius / Math.sin(fit / 2)) * 1.07;
  }

  private fitCamera(resetDirection: boolean): void {
    const w = Math.max(this.container.clientWidth, 1);
    const h = Math.max(this.container.clientHeight, 1);
    const aspect = w / h;
    if (resetDirection) this.camera.position.copy(DEFAULT_CAMERA_DIR);
    const direction = this.camera.position.clone().normalize();
    this.camera.position.copy(direction.multiplyScalar(this.cameraDistance(aspect)));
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
    const target = this.cameraDistance(this.camera.aspect);
    const direction = this.camera.position.clone().normalize();
    const current = this.camera.position.length();
    if (current < target * 0.75 || current > target * 1.35) {
      this.camera.position.copy(direction.multiplyScalar(target));
    }
    this.controls.update();
  }

  private loop = (): void => {
    this.raf = requestAnimationFrame(this.loop);
    const anim = this.activeAnimation;
    let finished = false;
    if (anim) {
      const t = Math.min(1, (performance.now() - anim.start) / anim.duration);
      const eased = easeInOutCubic(t);
      if (anim.kind === 'slash' && anim.slashSpin) {
        anim.slashSpin.quaternion.setFromAxisAngle(SLASH_AXIS, Math.PI * eased);
      } else if (anim.kind === 'twist') {
        if (anim.topSpin) anim.topSpin.rotation.y = -anim.x * SLOT_ANGLE * eased;
        if (anim.bottomSpin) anim.bottomSpin.rotation.y = anim.y * SLOT_ANGLE * eased;
      }
      finished = t >= 1;
    }
    this.controls.update();
    // Draw the final rotated frame before snapping pieces to their state so
    // the puzzle never flashes its pre-move pose at the end of a move.
    this.renderer.render(this.scene, this.camera);
    if (anim && finished) this.finishAnimation();
  };

  dispose(): void {
    cancelAnimationFrame(this.raf);
    this.cancelAnimation();
    this.resizeObserver.disconnect();
    this.controls.dispose();
    this.environment?.dispose();
    for (const geometry of this.geometries) geometry.dispose();
    for (const material of this.materials) material.dispose();
    this.renderer.dispose();
    this.renderer.domElement.remove();
  }
}
