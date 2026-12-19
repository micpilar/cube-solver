import type { BldInfo, SolveResult, StageResult } from './types';
import { el, formatDuration, formatInt, pairLetters, copyWithFeedback, byId } from './util';

export interface ResultRenderCallbacks {
  stageName: (id?: string) => string;
  methodName: (id?: string) => string;
  totalPlayableMoves: number;
  onPlaySolution: () => void;
  onPlayStage: (stagePosition: number) => void;
}

function resultChip(label: string, value: string): HTMLElement {
  const chip = el('span', 'result-chip');
  chip.append(el('strong', undefined, value), document.createTextNode(` ${label}`));
  return chip;
}

function buildBldCard(bld: BldInfo): HTMLElement {
  const card = el('div', 'bld-card');
  card.title = bld.memo || 'Blindfolded memo';

  const head = el('div', 'bld-card-head');
  head.appendChild(el('strong', undefined, 'Blindfolded memo & execution'));
  const chips = el('div', 'result-stats');
  chips.style.marginTop = '0';
  const addChip = (text: string) => {
    const c = el('span', 'stage-chip');
    c.textContent = text;
    chips.appendChild(c);
  };
  addChip(`Method: ${bld.method}`);
  addChip(`${bld.edgeLetters} edge letters`);
  addChip(`${bld.cornerLetters} corner letters`);
  addChip(`Parity: ${bld.parity ? 'yes' : 'no'}`);
  head.appendChild(chips);
  card.appendChild(head);

  const memoGrid = el('div', 'memo-grid');
  const addMemo = (label: string, letters: string) => {
    const box = el('div', 'memo-box');
    box.appendChild(el('div', 'option-label', label));
    box.appendChild(el('div', 'memo-letters', pairLetters(letters)));
    memoGrid.appendChild(box);
  };
  addMemo('Edges (Speffz)', bld.edgeMemo);
  addMemo('Corners (Speffz)', bld.cornerMemo);
  card.appendChild(memoGrid);

  if (bld.groups && bld.groups.length > 0) {
    const list = el('ol', 'bld-groups');
    for (const group of bld.groups) {
      list.appendChild(el('li', undefined, group));
    }
    card.appendChild(list);
  }
  return card;
}

function buildStageCard(
  st: StageResult,
  stagePosition: number,
  range: { start: number; end: number } | undefined,
  genericPuzzle: boolean,
  cb: ResultRenderCallbacks,
): HTMLElement {
  const card = el('div', 'stage-card' + (st.fallback ? ' fallback' : ''));
  const start = range?.start ?? -1;
  const end = range?.end ?? -1;
  card.dataset.stageIndex = String(st.index ?? stagePosition + 1);
  card.dataset.stagePos = String(stagePosition);
  card.dataset.stageId = st.id;
  card.dataset.start = String(start);
  card.dataset.end = String(end);

  const head = el('div', 'stage-card-head');
  head.appendChild(el('span', 'stage-index', String(st.index ?? stagePosition + 1)));
  head.appendChild(el('span', 'stage-name', st.name));

  if (st.case) {
    const c = el('span', 'stage-chip case', `Case ${st.case}`);
    head.appendChild(c);
  }
  if (st.fallback) {
    head.appendChild(el('span', 'stage-chip fallback', 'Fallback'));
  }
  const moveCount = st.moveCount ?? st.moves?.length ?? 0;
  if (moveCount === 0) {
    head.appendChild(el('span', 'stage-chip no-moves', 'No moves'));
  }

  const right = el('div', 'stage-head-right');
  const playBtn = el('button', 'stage-mini-btn', '▶ Play');
  playBtn.type = 'button';
  playBtn.title = 'Play this stage on the 3D view';
  const hasMoves = end > start && range !== undefined;
  playBtn.disabled = !hasMoves;
  if (hasMoves) {
    playBtn.addEventListener('click', () => cb.onPlayStage(stagePosition));
  }
  const copyBtn = el('button', 'stage-mini-btn', 'Copy');
  copyBtn.type = 'button';
  copyBtn.title = 'Copy stage algorithm';
  copyBtn.disabled = !st.alg;
  if (st.alg) {
    copyBtn.addEventListener('click', () => {
      void copyWithFeedback(copyBtn, st.alg);
    });
  }
  right.append(playBtn, copyBtn);
  head.appendChild(right);
  card.appendChild(head);

  const alg = el('div', 'stage-alg' + (st.alg ? '' : ' empty'), st.alg || '(no moves)');
  card.appendChild(alg);

  const metaParts = genericPuzzle
    ? [`${moveCount} move${moveCount === 1 ? '' : 's'}`, formatDuration(st.elapsedMs ?? 0)]
    : [
        `${moveCount} move${moveCount === 1 ? '' : 's'}`,
        `${st.htm ?? 0} HTM`,
        `${st.qtm ?? 0} QTM`,
        formatDuration(st.elapsedMs ?? 0),
      ];
  if ((st.nodes ?? 0) > 0) metaParts.push(`${formatInt(st.nodes)} nodes`);
  card.appendChild(el('div', 'stage-meta-line', metaParts.join(' · ')));

  if (st.note) {
    card.appendChild(el('div', 'stage-note', st.note));
  }
  return card;
}

export function renderResult(
  result: SolveResult,
  stageRanges: { start: number; end: number }[],
  cb: ResultRenderCallbacks,
): void {
  const content = byId<HTMLDivElement>('resultContent');
  const empty = byId<HTMLDivElement>('resultEmpty');
  content.innerHTML = '';
  content.classList.remove('hidden');
  empty.classList.add('hidden');

  const complete = result.complete !== false;
  const genericPuzzle = Boolean(result.puzzle && result.puzzle !== '3x3');
  const metaMetric = genericPuzzle
    ? `${result.moveCount ?? 0} move${(result.moveCount ?? 0) === 1 ? '' : 's'}`
    : `${result.htm ?? 0} HTM`;
  byId<HTMLSpanElement>('resultMeta').textContent = complete
    ? `${metaMetric} · verified`
    : 'Partial plan · verified';

  const summary = el('div', 'result-summary' + (complete ? '' : ' partial'));
  const top = el('div', 'result-topline');
  const badge = el('span', 'verified-badge');
  badge.appendChild(el('span', undefined, '✓'));
  badge.appendChild(
    el(
      'span',
      undefined,
      complete ? 'Verified solution' : result.singleStage ? 'Verified stage solve' : 'Verified partial solve',
    ),
  );
  top.appendChild(badge);
  if (result.beta) {
    const beta = el('span', 'beta-badge', 'BETA');
    beta.title = 'Beta method — full soak coverage pending';
    top.appendChild(beta);
  }
  const usesNeutrality = ['cfop', 'roux', 'zz', 'petrus'].includes(result.method ?? '');
  const neutralityText =
    usesNeutrality && result.neutrality
      ? ` · ${result.neutralityLabel ?? result.neutrality} frame`
      : '';
  const multiText =
    (result.solutionsFound ?? 0) > 1 ? ` · best of ${result.solutionsFound} candidates` : '';
  top.appendChild(
    el('span', 'section-sub', `${cb.methodName(result.method)}${neutralityText}${multiText}`),
  );
  summary.appendChild(top);

  const singleName = result.singleStage ? cb.stageName(result.singleStage) : '';
  const stopName = result.stopAfter ? cb.stageName(result.stopAfter) : '';
  let headline: string;
  if (complete) headline = genericPuzzle ? 'Full puzzle solved' : 'Full cube solved';
  else if (result.singleStage) headline = `Stage solved: ${singleName}`;
  else if (result.stopAfter) headline = `Stopped after ${stopName}`;
  else headline = 'Partial plan solved';
  summary.appendChild(el('div', 'result-headline', headline));

  let subline: string;
  if (complete) {
    if ((result.moveCount ?? 0) === 0) {
      subline = 'The input already satisfied the full plan — no moves were required.';
    } else {
      subline = genericPuzzle
        ? 'Every stage goal was checked on the physical and canonical puzzle state; the final state is solved.'
        : 'Every stage goal was checked on the physical and canonical cube state; the final cube is solved.';
    }
  } else if (result.singleStage) {
    subline = 'Preconditions were validated before solving; the selected stage goal was verified and other pieces were left untouched.';
  } else {
    subline = genericPuzzle
      ? 'The truncated plan was verified at its final stage goal — this is not a full puzzle solve.'
      : 'The truncated plan was verified at its final stage goal — this is not a full cube solve.';
  }
  summary.appendChild(el('div', 'result-subline', subline));

  const stats = el('div', 'result-stats');
  if (genericPuzzle) {
    stats.appendChild(resultChip('moves', String(result.moveCount ?? 0)));
    stats.appendChild(resultChip('elapsed', formatDuration(result.elapsedMs ?? 0)));
    stats.appendChild(resultChip('nodes', formatInt(result.nodes ?? 0)));
    if ((result.solutionsFound ?? 0) > 1) {
      stats.appendChild(resultChip('candidates', String(result.solutionsFound)));
    }
  } else {
    stats.appendChild(resultChip('HTM', String(result.htm ?? 0)));
    stats.appendChild(resultChip('QTM', String(result.qtm ?? 0)));
    stats.appendChild(resultChip('moves', String(result.moveCount ?? 0)));
    stats.appendChild(resultChip('elapsed', formatDuration(result.elapsedMs ?? 0)));
    stats.appendChild(resultChip('nodes', formatInt(result.nodes ?? 0)));
    if ((result.solutionsFound ?? 0) > 1) {
      stats.appendChild(resultChip('candidates', String(result.solutionsFound)));
    }
  }
  summary.appendChild(stats);
  content.appendChild(summary);

  // Solution block
  const solBlock = el('div', 'solution-block');
  const solHead = el('div', 'solution-block-head');
  solHead.appendChild(el('span', 'option-label', 'Solution'));
  const actions = el('div', 'solution-actions');
  const playBtn = el('button', 'btn secondary small', '▶ Play solution');
  playBtn.type = 'button';
  playBtn.title = 'Play the full solution from the input state';
  playBtn.disabled = cb.totalPlayableMoves === 0;
  playBtn.addEventListener('click', () => cb.onPlaySolution());
  const copyBtn = el('button', 'btn ghost small', 'Copy');
  copyBtn.type = 'button';
  copyBtn.title = 'Copy the full solution';
  copyBtn.disabled = !result.solution;
  copyBtn.addEventListener('click', () => {
    void copyWithFeedback(copyBtn, result.solution ?? '');
  });
  actions.append(playBtn, copyBtn);
  solHead.appendChild(actions);
  solBlock.appendChild(solHead);
  const algText = result.solution && result.solution.trim().length > 0;
  solBlock.appendChild(
    el('pre', 'solution-text' + (algText ? '' : ' empty'), algText ? result.solution! : 'No moves needed — the input already satisfies this plan.'),
  );
  content.appendChild(solBlock);

  if (!complete) {
    let note: string;
    if (result.singleStage) {
      note = `Single-stage mode executed only “${singleName}”. Preconditions were checked at solve start and the stage goal was verified.`;
    } else {
      note = `Stopped after “${stopName}” via the Stop after setting. The truncated plan was verified at its final stage goal; choose “Solve full plan” for the complete solution.`;
    }
    content.appendChild(el('div', 'partial-note', note));
  }

  if (result.bld) {
    content.appendChild(buildBldCard(result.bld));
  }

  if (result.stages && result.stages.length > 0) {
    const title = el('div', 'option-label', `Stage breakdown (${result.stages.length})`);
    title.style.marginTop = '14px';
    title.style.marginBottom = '0';
    content.appendChild(title);
    const list = el('div', 'stage-list');
    result.stages.forEach((st, i) => {
      list.appendChild(buildStageCard(st, i, stageRanges[i], genericPuzzle, cb));
    });
    content.appendChild(list);
  }
}

export function renderFailureResult(result: SolveResult): void {
  const content = byId<HTMLDivElement>('resultContent');
  const empty = byId<HTMLDivElement>('resultEmpty');
  content.innerHTML = '';
  content.classList.remove('hidden');
  empty.classList.add('hidden');
  const cancelled = result.error === 'cancelled';
  byId<HTMLSpanElement>('resultMeta').textContent = cancelled ? 'Cancelled' : 'Failed';
  const card = el('div', cancelled ? 'result-cancelled' : 'result-error');
  if (cancelled) {
    card.appendChild(el('strong', undefined, 'Solve cancelled'));
    card.appendChild(
      document.createTextNode(' The puzzle input is unchanged. Adjust the plan or press Solve to try again.'),
    );
  } else {
    card.appendChild(el('strong', undefined, 'Solve failed'));
    card.appendChild(document.createTextNode(result.error ?? 'The solver could not complete this plan.'));
  }
  content.appendChild(card);
}
