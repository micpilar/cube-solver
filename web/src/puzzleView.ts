// Renderer-agnostic puzzle view contract. Cube3D implements this for 3x3 and
// Square1View implements it for the two-layer Square-1 puzzle.
export interface PuzzleView {
  setState(state: string): void;
  getState(): string;
  setPaintMode(enabled: boolean): void;
  setPaintColor(letter: string): void;
  isAnimating(): boolean;
  animateMove(token: string, durationMs: number): Promise<void>;
  cancelAnimation(): void;
  resetView(): void;
  dispose(): void;
}
