import * as THREE from 'three';
import { OrbitControls } from 'three/examples/jsm/controls/OrbitControls.js';
import {
  FACE_COLORS,
  faceletToColorIndex,
  nxnFaceletDefs,
  parseNxnMove,
  solvedCubeState,
  type Vec3,
} from './cubeMoves';
import type { PuzzleView } from './puzzleView';

interface Cubie {
  obj: THREE.Group;
  home: Vec3;
}

interface ActiveAnimation {
  group: THREE.Group;
  axis: 0 | 1 | 2;
  angle: number;
  start: number;
  duration: number;
  cubies: Cubie[];
  resolve: () => void;
}

export interface Cube3DCallbacks {
  onStickerClick?: (faceletIndex: number) => void;
}

function roundedSquareGeometry(size: number, radius: number): THREE.ShapeGeometry {
  const s = size / 2;
  const r = radius;
  const shape = new THREE.Shape();
  shape.moveTo(-s + r, -s);
  shape.lineTo(s - r, -s);
  shape.quadraticCurveTo(s, -s, s, -s + r);
  shape.lineTo(s, s - r);
  shape.quadraticCurveTo(s, s, s - r, s);
  shape.lineTo(-s + r, s);
  shape.quadraticCurveTo(-s, s, -s, s - r);
  shape.lineTo(-s, -s + r);
  shape.quadraticCurveTo(-s, -s, -s + r, -s);
  return new THREE.ShapeGeometry(shape, 6);
}

function rotatePlaneToNormal(mesh: THREE.Mesh, n: Vec3): void {
  if (n[1] === 1) mesh.rotation.x = -Math.PI / 2;
  else if (n[1] === -1) mesh.rotation.x = Math.PI / 2;
  else if (n[0] === 1) mesh.rotation.y = Math.PI / 2;
  else if (n[0] === -1) mesh.rotation.y = -Math.PI / 2;
  else if (n[2] === -1) mesh.rotation.y = Math.PI;
}

function easeInOutCubic(t: number): number {
  return t < 0.5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) / 2;
}

export class Cube3D implements PuzzleView {
  private container: HTMLElement;
  private renderer: THREE.WebGLRenderer;
  private scene: THREE.Scene;
  private cubeRoot: THREE.Group;
  private camera: THREE.PerspectiveCamera;
  private controls: OrbitControls;
  private cubies: Cubie[] = [];
  private cubieByPos = new Map<string, Cubie>();
  private stickerMeshes: THREE.Mesh[] = [];
  private stickerMaterials: THREE.MeshStandardMaterial[] = [];
  private buildGeometries: THREE.BufferGeometry[] = [];
  private buildMaterials: THREE.Material[] = [];
  private raycaster = new THREE.Raycaster();
  private size = 3;
  private facelets = '';
  private paintMode = false;
  private paintColor = 'U';
  private callbacks: Cube3DCallbacks;
  private activeAnimation: ActiveAnimation | null = null;
  private raf = 0;
  private resizeObserver: ResizeObserver;
  private pointerDown: { x: number; y: number; id: number } | null = null;

  constructor(container: HTMLElement, callbacks: Cube3DCallbacks = {}, size = 3) {
    this.container = container;
    this.callbacks = callbacks;
    this.size = Number.isInteger(size) && size >= 2 ? size : 3;
    this.scene = new THREE.Scene();
    // Display the cube with white (U) on the bottom by default. Rotating the
    // whole cube root keeps animation groups and raycasting in cube space.
    this.cubeRoot = new THREE.Group();
    this.cubeRoot.rotation.z = Math.PI;
    this.scene.add(this.cubeRoot);

    const w = Math.max(container.clientWidth, 300);
    const h = Math.max(container.clientHeight, 300);
    this.camera = new THREE.PerspectiveCamera(38, w / h, 0.1, 100);
    this.camera.position.set(4.6, 4.8, 6.6);
    this.camera.lookAt(0, 0, 0);

    this.renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true, powerPreference: 'high-performance' });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    this.renderer.setSize(w, h, false);
    this.renderer.outputColorSpace = THREE.SRGBColorSpace;
    this.renderer.domElement.className = 'cube-canvas';
    this.renderer.domElement.setAttribute('aria-label', `Interactive 3D Rubik's cube`);
    container.appendChild(this.renderer.domElement);

    this.controls = new OrbitControls(this.camera, this.renderer.domElement);
    this.controls.enableDamping = true;
    this.controls.dampingFactor = 0.08;
    this.controls.enablePan = false;
    this.controls.minDistance = 5.2;
    this.controls.maxDistance = 14;
    this.controls.rotateSpeed = 0.75;
    this.controls.zoomSpeed = 0.8;
    this.controls.target.set(0, 0, 0);

    const ambient = new THREE.AmbientLight(0xffffff, 1.45);
    this.scene.add(ambient);
    const key = new THREE.DirectionalLight(0xffffff, 2.25);
    key.position.set(6, 9, 7);
    this.scene.add(key);
    const fill = new THREE.DirectionalLight(0x9db8ff, 1.0);
    fill.position.set(-7, -3, -5);
    this.scene.add(fill);
    const rim = new THREE.DirectionalLight(0xffffff, 0.7);
    rim.position.set(-4, 6, -7);
    this.scene.add(rim);

    this.buildCube();
    this.facelets = solvedCubeState(this.size);
    this.setFacelets(this.facelets);
    this.fitCamera(false);

    this.resizeObserver = new ResizeObserver(() => this.onResize());
    this.resizeObserver.observe(container);

    this.renderer.domElement.addEventListener('pointerdown', this.onPointerDown);
    this.renderer.domElement.addEventListener('pointerup', this.onPointerUp);

    this.loop();
  }

  private clearCube(): void {
    this.cancelAnimation();
    this.cubeRoot.clear();
    for (const geo of this.buildGeometries) geo.dispose();
    for (const mat of this.buildMaterials) mat.dispose();
    this.buildGeometries = [];
    this.buildMaterials = [];
    this.cubies = [];
    this.cubieByPos.clear();
    this.stickerMeshes = [];
    this.stickerMaterials = [];
  }

  private buildCube(): void {
    const n = this.size;
    const half = (n - 1) / 2;
    this.cubeRoot.scale.setScalar(3 / n);
    this.renderer.domElement.setAttribute(
      'aria-label',
      n === 3 ? "Interactive 3D Rubik's cube" : `Interactive 3D ${n}x${n}x${n} cube`,
    );

    const bodyGeo = new THREE.BoxGeometry(0.95, 0.95, 0.95);
    const bodyMat = new THREE.MeshStandardMaterial({
      color: 0x10131b,
      roughness: 0.5,
      metalness: 0.1,
    });
    const stickerGeo = roundedSquareGeometry(0.8, n <= 3 ? 0.11 : n <= 5 ? 0.08 : 0.05);
    this.buildGeometries.push(bodyGeo, stickerGeo);
    this.buildMaterials.push(bodyMat);
    const stickerOffset = 0.493;

    // Model cubies on the integer grid used by the NxN engine (step 2) and
    // render at half scale so adjacent cubies are one world unit apart.
    for (let x = -(n - 1); x <= n - 1; x += 2) {
      for (let y = -(n - 1); y <= n - 1; y += 2) {
        for (let z = -(n - 1); z <= n - 1; z += 2) {
          if (Math.abs(x) !== n - 1 && Math.abs(y) !== n - 1 && Math.abs(z) !== n - 1) continue;
          const group = new THREE.Group();
          group.position.set(x / 2, y / 2, z / 2);
          const box = new THREE.Mesh(bodyGeo, bodyMat);
          group.add(box);
          const cubie: Cubie = { obj: group, home: [x, y, z] };
          this.cubies.push(cubie);
          this.cubieByPos.set(`${x},${y},${z}`, cubie);
          this.cubeRoot.add(group);
        }
      }
    }

    for (const def of nxnFaceletDefs(n)) {
      const cubie = this.cubieByPos.get(def.cubie.join(','));
      if (!cubie) continue;
      const mat = new THREE.MeshStandardMaterial({
        color: 0xffffff,
        roughness: 0.34,
        metalness: 0.02,
        side: THREE.FrontSide,
      });
      this.buildMaterials.push(mat);
      const mesh = new THREE.Mesh(stickerGeo, mat);
      mesh.position.set(def.normal[0] * stickerOffset, def.normal[1] * stickerOffset, def.normal[2] * stickerOffset);
      rotatePlaneToNormal(mesh, def.normal);
      mesh.userData.faceletIndex = def.index;
      cubie.obj.add(mesh);
      this.stickerMeshes[def.index] = mesh;
      this.stickerMaterials[def.index] = mat;
    }
    void half;
  }

  setSize(size: number): void {
    if (!Number.isInteger(size) || size < 2 || size === this.size) return;
    this.clearCube();
    this.size = size;
    this.buildCube();
    this.facelets = solvedCubeState(size);
    this.setFacelets(this.facelets);
  }

  setState(state: string): void {
    this.setFacelets(state);
  }

  getState(): string {
    return this.getFacelets();
  }

  setFacelets(facelets: string): void {
    this.facelets = facelets;
    for (let i = 0; i < this.stickerMaterials.length; i++) {
      const mat = this.stickerMaterials[i];
      if (!mat) continue;
      const ci = faceletToColorIndex(facelets[i] ?? 'U');
      mat.color.set(FACE_COLORS[ci]);
    }
  }

  getFacelets(): string {
    return this.facelets;
  }

  setPaintMode(enabled: boolean): void {
    this.paintMode = enabled;
    this.renderer.domElement.classList.toggle('paint-mode', enabled);
  }

  setPaintColor(letter: string): void {
    this.paintColor = letter;
  }

  isAnimating(): boolean {
    return this.activeAnimation !== null;
  }

  /** Animates one move layer rotation. Does not mutate facelet state itself. */
  animateMove(token: string, durationMs: number): Promise<void> {
    if (this.activeAnimation) {
      return Promise.reject(new Error('A cube move animation is already running'));
    }
    const parsed = parseNxnMove(token, this.size);
    const layer = parsed.layer;
    const group = new THREE.Group();
    this.cubeRoot.add(group);
    const affected: Cubie[] = [];
    for (const cubie of this.cubies) {
      if (layer.layers.includes(cubie.home[layer.axis])) {
        group.add(cubie.obj);
        affected.push(cubie);
      }
    }
    const duration = parsed.power === 2 ? durationMs * 1.35 : durationMs;
    return new Promise<void>((resolve) => {
      this.activeAnimation = {
        group,
        axis: layer.axis,
        angle: layer.angle,
        start: performance.now(),
        duration: Math.max(duration, 1),
        cubies: affected,
        resolve,
      };
    });
  }

  private finishAnimation(): void {
    const anim = this.activeAnimation;
    if (!anim) return;
    for (const cubie of anim.cubies) {
      this.cubeRoot.add(cubie.obj);
      cubie.obj.position.set(cubie.home[0] / 2, cubie.home[1] / 2, cubie.home[2] / 2);
      cubie.obj.rotation.set(0, 0, 0);
      cubie.obj.scale.set(1, 1, 1);
    }
    this.cubeRoot.remove(anim.group);
    this.activeAnimation = null;
    anim.resolve();
  }

  /** Immediately stops an in-flight animation (used when resetting/scrambling). */
  cancelAnimation(): void {
    if (this.activeAnimation) this.finishAnimation();
  }

  private setGroupAngle(group: THREE.Group, axis: 0 | 1 | 2, angle: number): void {
    group.rotation.set(0, 0, 0);
    if (axis === 0) group.rotation.x = angle;
    else if (axis === 1) group.rotation.y = angle;
    else group.rotation.z = angle;
  }

  private fitCamera(resetDirection: boolean): void {
    const w = Math.max(this.container.clientWidth, 1);
    const h = Math.max(this.container.clientHeight, 1);
    const aspect = w / h;
    if (resetDirection) this.camera.position.set(4.6, 4.8, 6.6);
    const dir = this.camera.position.clone().normalize();
    const dist = aspect < 0.85 ? 11.8 : aspect < 1.15 ? 10.4 : 9.2;
    this.camera.position.copy(dir.multiplyScalar(dist));
    this.camera.lookAt(0, 0, 0);
    this.controls.update();
  }

  /** Resets the camera to the default three-quarter view. */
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

  private onPointerDown = (e: PointerEvent): void => {
    if (e.button !== 0) return;
    this.pointerDown = { x: e.clientX, y: e.clientY, id: e.pointerId };
  };

  private onPointerUp = (e: PointerEvent): void => {
    const down = this.pointerDown;
    this.pointerDown = null;
    if (!down || e.button !== 0) return;
    if (Math.hypot(e.clientX - down.x, e.clientY - down.y) > 6) return;
    if (!this.paintMode || this.activeAnimation) return;
    const rect = this.renderer.domElement.getBoundingClientRect();
    const nx = ((e.clientX - rect.left) / rect.width) * 2 - 1;
    const ny = -((e.clientY - rect.top) / rect.height) * 2 + 1;
    this.raycaster.setFromCamera(new THREE.Vector2(nx, ny), this.camera);
    const hits = this.raycaster.intersectObjects(this.stickerMeshes, false);
    if (hits.length === 0) return;
    const idx = hits[0].object.userData.faceletIndex;
    if (typeof idx === 'number') {
      const newState = this.facelets.split('');
      if (newState[idx] === this.paintColor) return;
      this.callbacks.onStickerClick?.(idx);
    }
  };

  private loop = (): void => {
    this.raf = requestAnimationFrame(this.loop);
    const anim = this.activeAnimation;
    if (anim) {
      const t = Math.min(1, (performance.now() - anim.start) / anim.duration);
      const eased = easeInOutCubic(t);
      this.setGroupAngle(anim.group, anim.axis, anim.angle * eased);
    }
    this.controls.update();
    // Draw the final rotated frame before snapping cubies to their homes so
    // the cube never flashes a misaligned state. The next frame renders after
    // finishAnimation resolves and re-parents the layer.
    this.renderer.render(this.scene, this.camera);
    if (anim && (performance.now() - anim.start) / anim.duration >= 1) {
      this.finishAnimation();
    }
  };

  dispose(): void {
    cancelAnimationFrame(this.raf);
    this.resizeObserver.disconnect();
    this.renderer.domElement.removeEventListener('pointerdown', this.onPointerDown);
    this.renderer.domElement.removeEventListener('pointerup', this.onPointerUp);
    this.clearCube();
    this.controls.dispose();
    this.renderer.dispose();
    this.renderer.domElement.remove();
  }
}
