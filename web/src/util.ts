export function byId<T extends HTMLElement>(id: string): T {
  const node = document.getElementById(id);
  if (!node) throw new Error(`Missing element #${id}`);
  return node as T;
}

export function el<K extends keyof HTMLElementTagNameMap>(
  tag: K,
  className?: string,
  text?: string,
): HTMLElementTagNameMap[K] {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text !== undefined) node.textContent = text;
  return node;
}

export function clampPercent(value: number): number {
  return Math.max(0, Math.min(100, value));
}

export function formatInt(value: number): string {
  return Math.round(value).toLocaleString('en-US');
}

export function formatCompact(value: number): string {
  const abs = Math.abs(value);
  if (abs < 1000) return String(Math.round(value));
  if (abs < 1e6) return `${(value / 1e3).toFixed(abs >= 1e5 ? 1 : 2)}k`;
  if (abs < 1e9) return `${(value / 1e6).toFixed(abs >= 1e8 ? 1 : 2)}M`;
  return `${(value / 1e9).toFixed(2)}B`;
}

export function formatSpeed(nodesPerSec: number): string {
  if (!Number.isFinite(nodesPerSec) || nodesPerSec <= 0) return '—';
  return `${formatCompact(nodesPerSec)}/s`;
}

export function formatDuration(ms: number): string {
  if (!Number.isFinite(ms) || ms < 0) return '0 ms';
  if (ms < 1000) return `${Math.round(ms)} ms`;
  if (ms < 60000) return `${(ms / 1000).toFixed(2)} s`;
  const minutes = Math.floor(ms / 60000);
  const seconds = (ms % 60000) / 1000;
  return `${minutes}m ${seconds.toFixed(1)}s`;
}

export function pairLetters(memo: string): string {
  const clean = memo.replace(/\s+/g, '');
  if (!clean) return '—';
  const parts: string[] = [];
  for (let i = 0; i < clean.length; i += 2) parts.push(clean.slice(i, i + 2));
  return parts.join(' ');
}

export function capitalize(text: string): string {
  if (!text) return text;
  return text[0].toUpperCase() + text.slice(1);
}

export async function copyWithFeedback(button: HTMLButtonElement | null, text: string): Promise<void> {
  let ok = false;
  try {
    if (navigator.clipboard && window.isSecureContext) {
      await navigator.clipboard.writeText(text);
      ok = true;
    }
  } catch {
    ok = false;
  }
  if (!ok) {
    try {
      const ta = document.createElement('textarea');
      ta.value = text;
      ta.setAttribute('readonly', '');
      ta.style.position = 'fixed';
      ta.style.opacity = '0';
      document.body.appendChild(ta);
      ta.select();
      ok = document.execCommand('copy');
      ta.remove();
    } catch {
      ok = false;
    }
  }
  if (button) {
    const old = button.dataset.label ?? button.textContent ?? 'Copy';
    button.dataset.label = old;
    button.textContent = ok ? 'Copied ✓' : 'Copy failed';
    window.setTimeout(() => {
      if (button.isConnected) button.textContent = button.dataset.label ?? old;
    }, 1400);
  }
}
