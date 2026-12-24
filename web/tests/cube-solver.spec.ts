import { test, expect, type Page } from '@playwright/test';

const SCRAMBLE = "R U R' U' F2 L D B' R2 U2";
const SCRAMBLED_FACELETS = 'UDRUUBFLBDLBURLBRLUDRUFRRBDDULDDFFRDLFRDLLUBFUFBFBRFBL';
const SQ1_SOLVED = '001223445667899abbcddeff1';
const SQ1_SCRAMBLE = '(-2,-1)/(3,0)/(-4,-3)/';
const SQ1_SCRAMBLED_STATE = '22566799adde00bbc1ff83440';

function solvedCubeStateForTest(n: number): string {
  return ['U', 'R', 'F', 'D', 'L', 'B'].map((face) => face.repeat(n * n)).join('');
}

async function openApp(page: Page): Promise<void> {
  await page.goto('./');
  await expect(page.locator('#engineStatusText')).toContainText('Engine ready', { timeout: 30_000 });
  await expect(page.locator('#solveBtn')).toBeEnabled();
}

async function applyScramble(page: Page, scramble = SCRAMBLE): Promise<void> {
  await page.locator('#scrambleInput').fill(scramble);
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#scrambleError')).toBeHidden();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
}

async function selectMethod(page: Page, method: string): Promise<void> {
  await page.locator(`.method-tab[data-method="${method}"]`).click();
  await expect(page.locator(`.method-tab[data-method="${method}"]`)).toHaveClass(/active/);
}

async function solveAndWait(page: Page): Promise<void> {
  await expect(page.locator('#solveBtn')).toBeEnabled();
  await page.locator('#solveBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
}

test.beforeEach(async ({ page, context }) => {
  await context.grantPermissions(['clipboard-read', 'clipboard-write']);
  const errors: string[] = [];
  page.on('pageerror', (err) => errors.push(err.message));
  page.on('console', (msg) => {
    if (msg.type() === 'error') errors.push(msg.text());
  });
  (page as unknown as { __errors?: string[] }).__errors = errors;
});

test.afterEach(async ({ page }) => {
  const errors = (page as unknown as { __errors?: string[] }).__errors ?? [];
  expect(errors, `browser errors: ${errors.join(' | ')}`).toEqual([]);
});

test('loads the WASM engine, 3D cube and default CFOP plan', async ({ page }) => {
  await openApp(page);
  await expect(page.locator('canvas.cube-canvas')).toBeVisible();
  await expect(page.locator('.method-tab')).toHaveCount(6);
  await expect(page.locator('.method-tab[data-method="cfop"]')).toHaveClass(/active/);
  await expect(page.locator('#planStages .plan-step-name')).toHaveText(['Cross', 'F2L', 'OLL', 'PLL']);
  await expect(page.locator('#planMeta')).toHaveText('4 stages');
  await expect(page.locator('#resultEmpty')).toBeVisible();
  await expect(page.locator('#resultMeta')).toHaveText('No solution yet');
});

test('white-bottom neutrality labels and multi-solution search depth', async ({ page }) => {
  await openApp(page);
  const neutrality = page.locator('#neutralitySelect');
  await expect(neutrality).toHaveValue('fixed');
  await expect(neutrality.locator('option')).toHaveText([
    /White \(white-bottom only\)/,
    /White-Yellow \(white or yellow bottom\)/,
    /Full CN \(best of all 24 orientations\)/,
  ]);
  const depth = page.locator('#searchDepthSelect');
  await expect(depth).toBeVisible();
  await expect(depth).toHaveValue('normal');
  await expect(depth.locator('option')).toHaveText([
    /Off — single candidate/,
    /Normal — several candidates/,
    /Extended — many candidates/,
  ]);

  await applyScramble(page);
  await depth.selectOption('off');
  await solveAndWait(page);
  await expect(page.locator('.result-summary')).toContainText('White frame');
  const offText = await page.locator('#resultMeta').innerText();
  const offHtm = Number(offText.match(/(\d+) HTM/)?.[1] ?? 'NaN');
  expect(offHtm).toBeGreaterThan(0);

  await depth.selectOption('extended');
  await expect(page.locator('#resultContent')).toBeHidden();
  await solveAndWait(page);
  const extendedText = await page.locator('#resultMeta').innerText();
  const extendedHtm = Number(extendedText.match(/(\d+) HTM/)?.[1] ?? 'NaN');
  expect(extendedHtm).toBeLessThanOrEqual(offHtm);
  await expect(page.locator('.result-summary')).toContainText(/best of \d+ candidates/);
});

test('solves a solved cube with zero moves and shows verified stages', async ({ page }) => {
  await openApp(page);
  await solveAndWait(page);
  await expect(page.locator('.verified-badge')).toContainText('Verified solution');
  await expect(page.locator('.result-headline')).toHaveText('Full cube solved');
  await expect(page.locator('.solution-text')).toContainText('No moves needed');
  await expect(page.locator('#resultMeta')).toContainText('0 HTM');
  await expect(page.locator('.stage-card')).toHaveCount(4);
  await expect(page.locator('#playbackBar')).toBeHidden();
  await expect(page.locator('#statStage')).toHaveText('4 / 4');
});

test('scramble input updates cube, CFOP solves, playback and clipboard work', async ({ page }) => {
  await openApp(page);
  await applyScramble(page);
  await expect(page.locator('#stateMeta')).toHaveText('10-move scramble');
  await expect(page.locator('#faceletInput')).toHaveValue(SCRAMBLED_FACELETS);

  await solveAndWait(page);
  await expect(page.locator('.verified-badge')).toContainText('Verified solution');
  await expect(page.locator('.result-headline')).toHaveText('Full cube solved');
  const solution = (await page.locator('.solution-text').innerText()).trim();
  expect(solution.length).toBeGreaterThan(0);
  await expect(page.locator('.stage-card')).toHaveCount(4);
  await expect(page.locator('#resultMeta')).toContainText('HTM · verified');

  // Copy full solution
  await page.locator('.solution-actions button', { hasText: 'Copy' }).click();
  await expect.poll(async () => (await page.evaluate(() => navigator.clipboard.readText())).trim()).toBe(solution);

  // Playback bar starts at 0
  await expect(page.locator('#playbackBar')).toBeVisible();
  await expect(page.locator('#playbackCounter')).toHaveText(/^0 \/ \d+$/);
  const total = Number((await page.locator('#playbackCounter').innerText()).split('/')[1].trim());
  expect(total).toBeGreaterThan(0);

  // Play for a moment, then pause
  await page.locator('#playPauseBtn').click();
  await expect.poll(async () => Number((await page.locator('#playbackScrubber').inputValue())), { timeout: 5000 }).toBeGreaterThanOrEqual(1);
  await page.locator('#playPauseBtn').click();
  await expect(page.locator('#playbackCounter')).not.toHaveText(new RegExp(`^0 / ${total}$`));

  // Scrub to the end
  await page.locator('#playbackScrubber').evaluate((el: HTMLInputElement, max: string) => {
    el.value = max;
    el.dispatchEvent(new Event('input', { bubbles: true }));
  }, String(total));
  await expect(page.locator('#playbackCounter')).toHaveText(`${total} / ${total}`);
  await expect(page.locator('#playbackStage')).toHaveText('Cube solved');

  // Stage playback jumps to that stage range
  const firstStage = page.locator('.stage-card').first();
  const firstMoveCount = Number((await firstStage.getAttribute('data-end')) ?? '0');
  expect(firstMoveCount).toBeGreaterThan(0);
  await firstStage.locator('button', { hasText: 'Play' }).click();
  await expect(page.locator('#playbackStage')).toHaveText(/Cross|F2L|OLL|PLL/);
});

test('optimal fast, proven optimal and QTM with live progress', async ({ page }) => {
  await openApp(page);
  await selectMethod(page, 'optimal');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText(['Optimal (two-phase)']);
  await applyScramble(page);

  // Fast (cold table build shows live table + search progress)
  await page.locator('#optimalModeGroup [data-optimal-mode="fast"]').click();
  await page.locator('#solveBtn').click();
  await expect(page.locator('#progressStatus')).toHaveText('Running');
  await expect(page.locator('#solveBtnLabel')).toHaveText('Solving…');
  await expect(page.locator('#cancelBtn')).toBeVisible();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done');
  await expect(page.locator('.verified-badge')).toContainText('Verified solution');
  await expect(page.locator('.result-headline')).toHaveText('Full cube solved');
  await expect(page.locator('.result-summary')).not.toContainText('frame');
  await expect(page.locator('#statNodes')).not.toHaveText('0');
  await expect(page.locator('#statTables')).toHaveText('100%');
  await expect(page.locator('.stage-card')).toHaveCount(1);

  // Proven optimal (warm tables, HTM)
  await page.locator('#optimalModeGroup [data-optimal-mode="optimal"]').click();
  await expect(page.locator('#resultContent')).toBeHidden();
  await solveAndWait(page);
  await expect(page.locator('.result-headline')).toHaveText('Full cube solved');
  await expect(page.locator('.stage-card')).toHaveCount(1);

  // Proven optimal QTM
  await page.locator('#metricGroup [data-metric="QTM"]').click();
  await expect(page.locator('#resultContent')).toBeHidden();
  await solveAndWait(page);
  await expect(page.locator('.verified-badge')).toContainText('Verified solution');
  await expect(page.locator('.stage-card .stage-chip')).toHaveCount(0);
});

test('cancelling a running solve restores controls and reports cancellation', async ({ page }) => {
  await openApp(page);
  await selectMethod(page, 'optimal');
  await applyScramble(page);
  await page.locator('#optimalModeGroup [data-optimal-mode="optimal"]').click();
  await page.locator('#solveBtn').click();
  await expect(page.locator('#cancelBtn')).toBeVisible();
  await page.locator('#cancelBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 10_000 });
  await expect(page.locator('.result-cancelled')).toContainText('Solve cancelled');
  await expect(page.locator('#progressStatus')).toHaveText('Cancelled');
  await expect(page.locator('#resultMeta')).toHaveText('Cancelled');
  await expect(page.locator('#cancelBtn')).toBeHidden();
  await expect(page.locator('#solveBtn')).toBeEnabled();
  await expect(page.locator('#solveBtnLabel')).toHaveText('Solve cube');
  // Retrying after cancel works.
  await solveAndWait(page);
  await expect(page.locator('.verified-badge')).toContainText('Verified solution');
});

test('stop-after and single-stage modes validate and label partial plans', async ({ page }) => {
  await openApp(page);
  await applyScramble(page);

  await page.locator('#stopAfterSelect').selectOption('cross');
  await expect(page.locator('#planMeta')).toContainText('Stopped after Cross');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText(['Cross']);
  await solveAndWait(page);
  await expect(page.locator('.result-summary')).toHaveClass(/partial/);
  await expect(page.locator('.verified-badge')).toContainText('Verified partial solve');
  await expect(page.locator('.result-headline')).toHaveText('Stopped after Cross');
  await expect(page.locator('.partial-note')).toContainText('Stop after');
  await expect(page.locator('.stage-card')).toHaveCount(1);

  // Selecting single stage clears and disables stop-after.
  await page.locator('#singleStageSelect').selectOption('optimal');
  await expect(page.locator('#stopAfterSelect')).toBeDisabled();
  await expect(page.locator('#planMeta')).toHaveText('Single stage');
  await expect(page.locator('#planHint')).toContainText('preconditions');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText(['Optimal']);
  await solveAndWait(page);
  await expect(page.locator('.verified-badge')).toContainText('Verified stage solve');
  await expect(page.locator('.result-headline')).toContainText('Stage solved:');

  // Precondition failure is reported cleanly.
  await page.locator('#singleStageSelect').selectOption('');
  await selectMethod(page, 'cfop');
  await page.locator('#singleStageSelect').selectOption('coll');
  await expect(page.locator('#resultContent')).toBeHidden();
  await page.locator('#solveBtn').click();
  await expect(page.locator('.result-error')).toBeVisible({ timeout: 10_000 });
  await expect(page.locator('.result-error')).toContainText('precondition');
  await expect(page.locator('#progressStatus')).toHaveText('Failed');
  await expect(page.locator('#solveBtn')).toBeEnabled();
});

test('blindfolded mode shows Speffz memo, execution groups and supports OP edges', async ({ page }) => {
  await openApp(page);
  await selectMethod(page, 'bld');
  await expect(page.locator('#optBld')).toBeVisible();
  await applyScramble(page);
  await solveAndWait(page);
  await expect(page.locator('.verified-badge')).toContainText('Verified solution');
  await expect(page.locator('.bld-card')).toBeVisible();
  await expect(page.locator('.memo-box')).toHaveCount(2);
  const edges = (await page.locator('.memo-box').nth(0).locator('.memo-letters').innerText()).replace(/\s+/g, '');
  const corners = (await page.locator('.memo-box').nth(1).locator('.memo-letters').innerText()).replace(/\s+/g, '');
  expect(edges.length).toBeGreaterThan(0);
  expect(corners.length).toBeGreaterThan(0);
  expect((await page.locator('.bld-card-head').innerText())).toContain('M2/OP');
  await expect(page.locator('.bld-groups li').first()).toContainText('Edges');
  const groupCount = await page.locator('.bld-groups li').count();
  expect(groupCount).toBeGreaterThan(3);

  // Switch to Old Pochmann edges; result clears and re-solve uses OP.
  await page.locator('label[for="bldM2Toggle"]').click();
  await expect(page.locator('#bldM2Toggle')).not.toBeChecked();
  await expect(page.locator('#resultContent')).toBeHidden();
  await solveAndWait(page);
  await expect(page.locator('.bld-card-head')).toContainText('Old Pochmann');
  await expect(page.locator('.bld-groups li').first()).toContainText('Edges');
  await expect(page.locator('.bld-groups li').first()).toContainText('T-perm');
});

test('method-specific options update the resolved plan and validation', async ({ page }) => {
  await openApp(page);
  const planNames = page.locator('#planStages .plan-step-name');

  // CFOP deep subsets
  await page.locator('#llPlanSelect').selectOption('coll_epll');
  await expect(planNames).toHaveText(['Cross', 'F2L', 'EOLL (auto EO for COLL)', 'COLL', 'EPLL']);
  await page.locator('#llPlanSelect').selectOption('zbls_zbll');
  await expect(planNames).toHaveText(['Cross', 'F2L-1', 'ZBLS (last slot + EO)', 'ZBLL']);
  await page.locator('#llPlanSelect').selectOption('ollcp_epll');
  await expect(planNames).toHaveText(['Cross', 'F2L', 'OLLCP', 'EPLL']);
  await page.locator('#llPlanSelect').selectOption('vhls');
  await expect(planNames).toHaveText(['Cross', 'F2L-1', 'VHLS (last slot)', 'COLL', 'EPLL']);
  await page.locator('#llPlanSelect').selectOption('oll_pll');
  await page.locator('#ollLooksSelect').selectOption('2');
  await expect(planNames).toHaveText(['Cross', 'F2L', 'EOLL', 'OCLL', 'PLL']);
  await page.locator('#pllLooksSelect').selectOption('2');
  await expect(planNames).toHaveText(['Cross', 'F2L', 'EOLL', 'OCLL', 'CPLL', 'EPLL']);
  await page.locator('#ollLooksSelect').selectOption('1');
  await page.locator('#pllLooksSelect').selectOption('1');
  await page.locator('#llPlanSelect').selectOption('wv');
  await expect(planNames).toHaveText(['EOCross (cross + EO)', 'F2L-1 (EO-preserving)', 'WVLS (Winter Variation)', 'PLL']);

  // Custom chain validation
  await page.locator('#llPlanSelect').selectOption('custom');
  await expect(page.locator('#optCustomChain')).toBeVisible();
  await page.locator('#customChainInput').fill('zbll, eoll');
  await expect(page.locator('#planError')).toBeVisible();
  await expect(page.locator('#planError')).toContainText('must end with');
  await expect(page.locator('#solveBtn')).toBeDisabled();
  await expect(page.locator('#solveBtnLabel')).toHaveText('Fix configuration');
  await page.locator('.chain-presets [data-chain="coll, epll"]').click();
  await expect(page.locator('#planError')).toBeHidden();
  await expect(planNames).toHaveText(['Cross', 'F2L', 'EOLL (auto EO for COLL)', 'COLL', 'EPLL']);
  await expect(page.locator('#solveBtn')).toBeEnabled();

  // Roux EOLR and right block options
  await selectMethod(page, 'roux');
  await expect(page.locator('#optRouxEolr')).toBeVisible();
  await page.locator('#stopAfterSelect').selectOption('');
  await expect(planNames).toHaveText([
    'FB (first block)',
    'SB (second block)',
    'CMLL',
    'LSE 4a EO',
    'LSE 4b UL/UR',
    'LSE 4c L4E',
  ]);
  await page.locator('label[for="rouxEolrToggle"]').click();
  await expect(page.locator('#rouxEolrToggle')).toBeChecked();
  await expect(planNames).toHaveText([
    'FB (first block)',
    'SB (second block)',
    'CMLL',
    'LSE 4b EOLR (EO + UL/UR)',
    'LSE 4c L4E',
  ]);
  await page.locator('label[for="rouxRightBlockToggle"]').click();
  await expect(page.locator('#rouxRightBlockToggle')).toBeChecked();
  await expect(planNames.first()).toHaveText('FB (first block)');

  // ZZ EOCross + COLL
  await selectMethod(page, 'zz');
  await expect(page.locator('#optZzCross')).toBeVisible();
  await expect(planNames.first()).toHaveText('EOLine');
  await page.locator('label[for="zzCrossToggle"]').click();
  await expect(page.locator('#zzCrossToggle')).toBeChecked();
  await expect(planNames.first()).toHaveText('EOCross');
  await page.locator('#llPlanSelect').selectOption('coll_epll');
  await expect(planNames).toHaveText(['EOCross', 'F2L (EO-preserving)', 'COLL', 'EPLL']);

  // Petrus stages (last-layer plan persists across CFOP/ZZ/Petrus)
  await selectMethod(page, 'petrus');
  await page.locator('#llPlanSelect').selectOption('oll_pll');
  await expect(planNames).toHaveText([
    '2x2x2 block',
    '2x2x3 block',
    'EO (edge orientation)',
    'F2L',
    'OLL',
    'PLL',
  ]);
});

test('facelet validation, painting palette and cube reset controls', async ({ page }) => {
  await openApp(page);
  await page.locator('.facelet-details summary').click();
  await page.locator('#faceletInput').fill('X'.repeat(54));
  await page.locator('#applyFaceletBtn').click();
  await expect(page.locator('#faceletError')).toContainText('invalid');
  await expect(page.locator('#stateStatus')).toContainText('Solved cube');

  await page.locator('#faceletInput').fill(SCRAMBLED_FACELETS);
  await page.locator('#applyFaceletBtn').click();
  await expect(page.locator('#faceletError')).toHaveText('');
  await expect(page.locator('#stateStatus')).toContainText('Custom facelet state');

  // Painting mode UI
  await page.locator('#paintToggleBtn').click();
  await expect(page.locator('#paintPalette')).toBeVisible();
  await expect(page.locator('#paintHint')).toBeVisible();
  await expect(page.locator('#cubeModeBadge')).toHaveText('Painting stickers');
  await page.locator('.swatch-chip[data-color="R"]').click();
  await expect(page.locator('.swatch-chip[data-color="R"]')).toHaveClass(/active/);
  await expect(page.locator('.swatch-chip[data-color="U"]')).not.toHaveClass(/active/);

  // Random scramble and reset
  await page.locator('#randomScrambleBtn').click();
  await expect(page.locator('#scrambleInput')).not.toHaveValue('');
  await expect(page.locator('#stateStatus')).toContainText('Random scramble applied');
  await expect(page.locator('#paintPalette')).toBeHidden();
  await page.locator('#resetCubeBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Solved cube');
  await expect(page.locator('#scrambleInput')).toHaveValue('');
  await expect(page.locator('#faceletInput')).toHaveValue(
    'UUUUUUUUURRRRRRRRRFFFFFFFFFDDDDDDDDDLLLLLLLLLBBBBBBBBB',
  );
});

test('registry-driven puzzle selector lists implemented and planned puzzles', async ({ page }) => {
  await openApp(page);
  const select = page.locator('#puzzleSelect');
  await expect(select).toHaveValue('3x3');
  await expect(select).toBeEnabled();
  await expect(select.locator('option')).toHaveCount(16);
  await expect(select.locator('option[value="3x3"]')).toBeEnabled();
  await expect(select.locator('option[value="3x3"]')).toHaveText('3x3x3');
  await expect(select.locator('option[value="sq1"]')).toBeEnabled();
  await expect(select.locator('option[value="sq1"]')).toHaveText('Square-1');
  await expect(page.locator('#puzzleStatusBadge')).toHaveText('Implemented');
  await expect(page.locator('#puzzleMeta')).toContainText('54 facelets in URFDLB order');
  await expect(page.locator('#puzzlePlanned')).toBeHidden();

  const implemented: [string, string][] = [
    ['2x2', '2x2x2'],
    ['4x4', '4x4x4'],
    ['nxn', 'NxNxN'],
  ];
  for (const [id, name] of implemented) {
    const opt = select.locator(`option[value="${id}"]`);
    await expect(opt, id).toBeEnabled();
    await expect(opt, id).toHaveText(name);
    await expect(opt, id).toHaveAttribute('data-status', 'implemented');
  }

  // Explicit big-cube entries make 5x5 through 10x10 selectable directly.
  for (const size of [5, 6, 7, 8, 9, 10]) {
    const opt = select.locator(`option[value="nxn:${size}"]`);
    await expect(opt, `${size}x${size}x${size}`).toBeEnabled();
    await expect(opt, `${size}x${size}x${size}`).toHaveText(`${size}×${size}×${size}`);
    await expect(opt, `${size}x${size}x${size}`).toHaveAttribute('data-status', 'implemented');
    await expect(opt, `${size}x${size}x${size}`).toHaveAttribute('data-base-puzzle', 'nxn');
    await expect(opt, `${size}x${size}x${size}`).toHaveAttribute('data-cube-size', String(size));
  }

  const planned: [string, RegExp][] = [
    ['skewb', /Skewb — Planned · Optimal, Sarah's Advanced \(beta\), Layer-by-layer/],
    ['clock', /Rubik's Clock — Planned · Standard\/Flip, 7-Simul No-Flip \(beta\)/],
    ['megaminx', /Megaminx — Planned · Beginner layer-by-layer, Westlund S2L \+ 4LLL \(beta\)/],
    ['pyraminx', /Pyraminx — Planned · Optimal, Layer-by-layer, V-first\/1-Flip \(beta\)/],
    ['fto', /Face-Turning Octahedron — Planned · Beginner, Bencisco \(beta\)/],
  ];
  for (const [id, pattern] of planned) {
    const opt = select.locator(`option[value="${id}"]`);
    await expect(opt, id).toBeDisabled();
    await expect(opt, id).toHaveText(pattern);
    await expect(opt, id).toHaveAttribute('data-status', 'planned');
  }
});

test('Square-1 selector swaps view, method tabs and clears beta badges', async ({ page }) => {
  await openApp(page);
  await page.locator('#puzzleSelect').selectOption('sq1');
  await expect(page.locator('#cubeHeading')).toHaveText('Interactive Square-1');
  await expect(page.locator('#puzzleStatusBadge')).toHaveText('Implemented');
  await expect(page.locator('#puzzleMeta')).toContainText('25-char canonical slot string');
  await expect(page.locator('#stateInputLabel')).toHaveText('State input');
  await expect(page.locator('#applyFaceletBtn')).toHaveText('Apply state');
  await expect(page.locator('#faceletInput')).toHaveValue(SQ1_SOLVED);
  await expect(page.locator('#stateStatus')).toContainText('Solved Square-1');
  await expect(page.locator('#paintToggleBtn')).toBeHidden();
  await expect(page.locator('#paintPalette')).toBeHidden();
  await expect(page.locator('canvas.cube-canvas')).toBeVisible();
  await expect(page.locator('#solveBtnLabel')).toHaveText('Solve Square-1');
  await expect(page.locator('#solveBtn')).toBeEnabled();

  await expect(page.locator('.method-tab')).toHaveCount(2);
  await expect(page.locator('.method-tab[data-method="vandenbergh"]')).toHaveClass(/active/);
  await expect(page.locator('.method-tab[data-method="vandenbergh"] .beta-badge')).toHaveCount(0);
  await expect(page.locator('.method-tab[data-method="vandenbergh"]')).toHaveAttribute('data-beta', 'false');
  await expect(page.locator('.method-tab[data-method="lin"] .beta-badge')).toHaveCount(0);
  await expect(page.locator('.method-tab[data-method="lin"]')).toHaveAttribute('data-beta', 'false');
  await expect(page.locator('#methodBlurb')).toContainText('Cubeshape');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'Cubeshape',
    'Corner Orientation (CO)',
    'Edge Orientation (EO)',
    'Corner Permutation (CP)',
    'Edge Permutation (EP)',
  ]);
  await expect(page.locator('#planMeta')).toHaveText('5 stages');

  await page.locator('.method-tab[data-method="lin"]').click();
  await expect(page.locator('.method-tab[data-method="lin"]')).toHaveClass(/active/);
  await expect(page.locator('#methodBlurb')).toContainText('Orient Both Layers');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'Cubeshape',
    'Orient Both Layers (OBL)',
    'Permute Both Layers (PBL)',
  ]);
  await expect(page.locator('#planMeta')).toHaveText('3 stages');
  await expect(page.locator('#singleStageSelect option')).toHaveText([
    'None — run the method plan',
    'Cubeshape',
    'Orient Both Layers (OBL)',
    'Permute Both Layers (PBL)',
  ]);
  await expect(page.locator('#solveBtn')).toBeEnabled();
});

test('Square-1 scramble, solve, stage cards and playback work end to end', async ({ page }) => {
  await openApp(page);
  await page.locator('#puzzleSelect').selectOption('sq1');
  await expect(page.locator('#solveBtn')).toBeEnabled();

  await page.locator('#scrambleInput').fill(SQ1_SCRAMBLE);
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#scrambleError')).toBeHidden();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await expect(page.locator('#stateMeta')).toHaveText('6-move scramble');
  await expect(page.locator('#faceletInput')).toHaveValue(SQ1_SCRAMBLED_STATE);
  await expect(page.locator('#scrambleInput')).toHaveValue(SQ1_SCRAMBLE);

  await page.locator('#solveBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('.verified-badge')).toContainText('Verified solution');
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');
  await expect(page.locator('.result-summary')).toContainText('Vandenbergh');
  await expect(page.locator('.result-summary .beta-badge')).toHaveCount(0);
  await expect(page.locator('#resultMeta')).toContainText('moves · verified');
  await expect(page.locator('#resultMeta')).not.toContainText('HTM');
  await expect(page.locator('.stage-card')).toHaveCount(5);
  await expect(page.locator('.stage-card .stage-name')).toHaveText([
    'Cubeshape',
    'Corner Orientation (CO)',
    'Edge Orientation (EO)',
    'Corner Permutation (CP)',
    'Edge Permutation (EP)',
  ]);

  const solution = (await page.locator('.solution-text').innerText()).trim();
  expect(solution).toContain('/');
  expect(solution).toContain('(');
  await page.locator('.solution-actions button', { hasText: 'Copy' }).click();
  await expect.poll(async () => (await page.evaluate(() => navigator.clipboard.readText())).trim()).toBe(solution);

  await expect(page.locator('#playbackBar')).toBeVisible();
  await expect(page.locator('#playbackCounter')).toHaveText(/^0 \/ \d+$/);
  const total = Number((await page.locator('#playbackCounter').innerText()).split('/')[1].trim());
  expect(total).toBeGreaterThan(0);

  await page.locator('#playbackScrubber').evaluate((el: HTMLInputElement, max: string) => {
    el.value = max;
    el.dispatchEvent(new Event('input', { bubbles: true }));
  }, String(total));
  await expect(page.locator('#playbackCounter')).toHaveText(`${total} / ${total}`);
  await expect(page.locator('#playbackStage')).toHaveText('Puzzle solved');

  // Stage playback jumps to the selected stage range.
  const firstStage = page.locator('.stage-card').first();
  await expect(firstStage.locator('.stage-meta-line')).toContainText('5 moves');
  await firstStage.locator('button', { hasText: 'Play' }).click();
  await expect(page.locator('#playbackStage')).toHaveText(/Cubeshape|Corner Orientation/);

  // Reset restores the solved Square-1 canonical state and clears the result.
  await page.locator('#resetCubeBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Solved Square-1');
  await expect(page.locator('#faceletInput')).toHaveValue(SQ1_SOLVED);
  await expect(page.locator('#scrambleInput')).toHaveValue('');
  await expect(page.locator('#resultContent')).toBeHidden();
  await expect(page.locator('#playbackBar')).toBeHidden();
});

test('Square-1 Lin solves and enforces single-stage preconditions', async ({ page }) => {
  await openApp(page);
  await page.locator('#puzzleSelect').selectOption('sq1');
  await expect(page.locator('#solveBtn')).toBeEnabled();
  await page.locator('.method-tab[data-method="lin"]').click();
  await expect(page.locator('.method-tab[data-method="lin"]')).toHaveClass(/active/);
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'Cubeshape',
    'Orient Both Layers (OBL)',
    'Permute Both Layers (PBL)',
  ]);
  await expect(page.locator('#solveBtn')).toBeEnabled();

  await page.locator('#scrambleInput').fill(SQ1_SCRAMBLE);
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await page.locator('#solveBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('.verified-badge')).toContainText('Verified solution');
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');
  await expect(page.locator('.result-summary')).toContainText('Lin');
  await expect(page.locator('.result-summary .beta-badge')).toHaveCount(0);
  await expect(page.locator('#resultMeta')).toContainText('moves · verified');
  await expect(page.locator('.stage-card')).toHaveCount(3);
  await expect(page.locator('.stage-card .stage-name')).toHaveText([
    'Cubeshape',
    'Orient Both Layers (OBL)',
    'Permute Both Layers (PBL)',
  ]);

  const total = Number((await page.locator('#playbackCounter').innerText()).split('/')[1].trim());
  expect(total).toBeGreaterThan(0);
  await page.locator('#playbackScrubber').evaluate((el: HTMLInputElement, max: string) => {
    el.value = max;
    el.dispatchEvent(new Event('input', { bubbles: true }));
  }, String(total));
  await expect(page.locator('#playbackStage')).toHaveText('Puzzle solved');

  // Vandenbergh single-stage CO requires a cubic shape.
  await page.locator('.method-tab[data-method="vandenbergh"]').click();
  await expect(page.locator('#solveBtn')).toBeEnabled();
  await page.locator('#singleStageSelect').selectOption('co');
  await expect(page.locator('#planMeta')).toHaveText('Single stage');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText(['Corner Orientation (CO)']);
  await page.locator('#solveBtn').click();
  await expect(page.locator('.result-error')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('.result-error')).toContainText('precondition');
  await expect(page.locator('#progressStatus')).toHaveText('Failed');
  await expect(page.locator('#solveBtn')).toBeEnabled();
});

test('Square-1 random scramble, state input validation and reset controls', async ({ page }) => {
  await openApp(page);
  await page.locator('#puzzleSelect').selectOption('sq1');
  await expect(page.locator('#solveBtn')).toBeEnabled();

  await page.locator('#randomScrambleBtn').click();
  await expect(page.locator('#scrambleInput')).not.toHaveValue('');
  await expect(page.locator('#stateStatus')).toContainText('Random scramble applied');
  await expect(page.locator('#stateMeta')).toContainText(/-move scramble/);
  const canonical = await page.locator('#faceletInput').inputValue();
  expect(canonical).toMatch(/^[0-9a-f]{24}[01]$/);

  await page.locator('#resetCubeBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Solved Square-1');
  await expect(page.locator('#faceletInput')).toHaveValue(SQ1_SOLVED);
  await expect(page.locator('#scrambleInput')).toHaveValue('');

  await page.locator('.facelet-details summary').click();
  await page.locator('#faceletInput').fill('0'.repeat(25));
  await page.locator('#applyFaceletBtn').click();
  await expect(page.locator('#faceletError')).not.toHaveText('');
  await expect(page.locator('#stateStatus')).toContainText('Solved Square-1');

  await page.locator('#faceletInput').fill(SQ1_SCRAMBLED_STATE);
  await page.locator('#applyFaceletBtn').click();
  await expect(page.locator('#faceletError')).toHaveText('');
  await expect(page.locator('#stateStatus')).toContainText('Custom Square-1 state');
  await expect(page.locator('#stateMeta')).toHaveText('canonical state');
  await expect(page.locator('#faceletInput')).toHaveValue(SQ1_SCRAMBLED_STATE);
});

test('switching puzzles preserves per-puzzle input, scramble and method snapshots', async ({ page }) => {
  await openApp(page);
  await applyScramble(page);
  await selectMethod(page, 'roux');
  await expect(page.locator('#planStages .plan-step-name').first()).toHaveText('FB (first block)');

  await page.locator('#puzzleSelect').selectOption('sq1');
  await expect(page.locator('#faceletInput')).toHaveValue(SQ1_SOLVED);
  await expect(page.locator('#methodBlurb')).toContainText('Cubeshape');
  await page.locator('#scrambleInput').fill(SQ1_SCRAMBLE);
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#faceletInput')).toHaveValue(SQ1_SCRAMBLED_STATE);
  await page.locator('.method-tab[data-method="lin"]').click();
  await expect(page.locator('.method-tab[data-method="lin"]')).toHaveClass(/active/);

  await page.locator('#puzzleSelect').selectOption('3x3');
  await expect(page.locator('#cubeHeading')).toHaveText('Interactive cube');
  await expect(page.locator('#faceletInput')).toHaveValue(SCRAMBLED_FACELETS);
  await expect(page.locator('#scrambleInput')).toHaveValue(SCRAMBLE);
  await expect(page.locator('#faceletInput')).not.toHaveValue(/^[0-9a-f]{24}[01]$/);
  await expect(page.locator('#solveBtnLabel')).toHaveText('Solve cube');
  await expect(page.locator('.method-tab[data-method="roux"]')).toHaveClass(/active/);
  await expect(page.locator('#planStages .plan-step-name').first()).toHaveText('FB (first block)');
  await expect(page.locator('canvas.cube-canvas')).toBeVisible();

  await page.locator('#puzzleSelect').selectOption('sq1');
  await expect(page.locator('#faceletInput')).toHaveValue(SQ1_SCRAMBLED_STATE);
  await expect(page.locator('#scrambleInput')).toHaveValue(SQ1_SCRAMBLE);
  await expect(page.locator('#methodBlurb')).toContainText('Orient Both Layers');
  await expect(page.locator('.method-tab[data-method="lin"]')).toHaveClass(/active/);
  await expect(page.locator('#solveBtnLabel')).toHaveText('Solve Square-1');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'Cubeshape',
    'Orient Both Layers (OBL)',
    'Permute Both Layers (PBL)',
  ]);
});


async function faceletLength(page: Page): Promise<number> {
  return (await page.locator('#faceletInput').inputValue()).length;
}

test('2x2 selector, options and verified solves', async ({ page }) => {
  await openApp(page);
  await page.locator('#puzzleSelect').selectOption('2x2');
  await expect(page.locator('#cubeHeading')).toHaveText('Interactive 2x2x2');
  await expect(page.locator('#puzzleStatusBadge')).toHaveText('Implemented');
  await expect(page.locator('#puzzleMeta')).toContainText('24 facelets in URFDLB order');
  await expect(page.locator('#stateInputLabel')).toHaveText('Facelet / state input');
  await expect(page.locator('#stateInputHint')).toHaveText('24 characters · canonical state');
  await expect(page.locator('#faceletInput')).toHaveValue(solvedCubeStateForTest(2));
  await expect(page.locator('#stateStatus')).toContainText('Solved cube');
  await expect(page.locator('#sizeField')).toBeHidden();
  await expect(page.locator('#solveBtnLabel')).toHaveText('Solve 2x2x2');
  await expect(page.locator('#solveBtn')).toBeEnabled();
  await expect(page.locator('#paintToggleBtn')).toBeVisible();
  await page.locator('#paintToggleBtn').click();
  await expect(page.locator('#paintPalette')).toBeVisible();
  await page.locator('#paintToggleBtn').click();
  await expect(page.locator('#paintPalette')).toBeHidden();

  await expect(page.locator('.method-tab')).toHaveCount(3);
  await expect(page.locator('.method-tab[data-method="optimal"]')).toHaveClass(/active/);
  await expect(page.locator('.method-tab[data-method="optimal"] .beta-badge')).toHaveCount(0);
  await expect(page.locator('.method-tab[data-method="ortega"] .beta-badge')).toHaveCount(0);
  await expect(page.locator('.method-tab[data-method="lbl"] .beta-badge')).toHaveCount(0);
  await expect(page.locator('.method-tab[data-method="ortega"]')).toHaveAttribute('data-beta', 'false');
  await expect(page.locator('.method-tab[data-method="lbl"]')).toHaveAttribute('data-beta', 'false');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText(['Optimal']);
  await expect(page.locator('#planMeta')).toHaveText('1 stage');

  await expect(page.locator('#optCubeParity')).toBeHidden();
  await expect(page.locator('#optCubeMetric')).toBeVisible();
  await expect(page.locator('#optCubeOptimalMode')).toBeVisible();
  await expect(page.locator('#optCubeLlPlan')).toBeHidden();
  await expect(page.locator('#cubeOptionsArea')).toBeVisible();
  await expect(page.locator('#optionsArea')).toBeHidden();

  await page.locator('#cubeMetricGroup [data-cube-metric="QTM"]').click();
  await expect(page.locator('#cubeMetricGroup [data-cube-metric="QTM"]')).toHaveAttribute('aria-pressed', 'true');
  await expect(page.locator('#cubeMetricGroup [data-cube-metric="HTM"]')).toHaveAttribute('aria-pressed', 'false');
  await page.locator('#cubeMetricGroup [data-cube-metric="HTM"]').click();

  await page.locator('#scrambleInput').fill("R U R' F2");
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#scrambleError')).toBeHidden();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await expect(page.locator('#stateMeta')).toHaveText('4-move scramble');
  expect(await faceletLength(page)).toBe(24);
  expect(await page.locator('#faceletInput').inputValue()).not.toBe(solvedCubeStateForTest(2));

  await page.locator('#solveBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('.verified-badge')).toContainText('Verified solution');
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');
  await expect(page.locator('.result-summary .beta-badge')).toHaveCount(0);
  await expect(page.locator('#resultMeta')).toContainText('moves · verified');
  await expect(page.locator('#resultMeta')).not.toContainText('HTM');
  await expect(page.locator('.stage-card')).toHaveCount(1);
  await expect(page.locator('.stage-card .stage-name')).toHaveText(['Optimal']);
  const total = Number((await page.locator('#playbackCounter').innerText()).split('/')[1].trim());
  expect(total).toBeGreaterThan(0);
  await page.locator('#playbackScrubber').evaluate((el: HTMLInputElement, max: string) => {
    el.value = max;
    el.dispatchEvent(new Event('input', { bubbles: true }));
  }, String(total));
  await expect(page.locator('#playbackStage')).toHaveText('Puzzle solved');

  await page.locator('#resetCubeBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Solved cube');
  await expect(page.locator('#faceletInput')).toHaveValue(solvedCubeStateForTest(2));
  await expect(page.locator('#resultContent')).toBeHidden();
  await expect(page.locator('#playbackBar')).toBeHidden();

  await page.locator('.method-tab[data-method="ortega"]').click();
  await expect(page.locator('.method-tab[data-method="ortega"]')).toHaveClass(/active/);
  await expect(page.locator('#planStages .plan-step-name')).toHaveText(['First face', 'OLL', 'PBL']);
  await expect(page.locator('#planMeta')).toHaveText('3 stages');
  await expect(page.locator('#optCubeParity')).toBeHidden();
  await expect(page.locator('#optCubeMetric')).toBeHidden();
  await expect(page.locator('#optCubeOptimalMode')).toBeHidden();
  await expect(page.locator('#optCubeLlPlan')).toBeVisible();
  await expect(page.locator('#cubeOptionsArea')).toBeVisible();
  await expect(page.locator('#singleStageSelect option')).toHaveText([
    'None — run the method plan',
    'First face',
    'OLL',
    'PBL',
  ]);

  await page.locator('#scrambleInput').fill("R U R' F2");
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await page.locator('#solveBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');
  await expect(page.locator('.result-summary .beta-badge')).toHaveCount(0);
  await expect(page.locator('.stage-card .stage-name')).toHaveText(['First face', 'OLL', 'PBL']);

  await page.locator('.method-tab[data-method="lbl"]').click();
  await expect(page.locator('.method-tab[data-method="lbl"]')).toHaveClass(/active/);
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'First layer',
    'Orient last layer',
    'Permute last layer',
  ]);
  await expect(page.locator('#optCubeLlPlan')).toBeVisible();
  await expect(page.locator('#optCubeMetric')).toBeHidden();
  await expect(page.locator('#solveBtn')).toBeEnabled();
});

test('4x4 reduction and Yau options, stop-after, single-stage and parity', async ({ page }) => {
  await openApp(page);
  await page.locator('#puzzleSelect').selectOption('4x4');
  await expect(page.locator('#cubeHeading')).toHaveText('Interactive 4x4x4');
  await expect(page.locator('#puzzleMeta')).toContainText('96 facelets in URFDLB order');
  await expect(page.locator('#stateInputHint')).toHaveText('96 characters · canonical state');
  await expect(page.locator('#faceletInput')).toHaveValue(solvedCubeStateForTest(4));
  await expect(page.locator('#stateStatus')).toContainText('Solved cube');
  await expect(page.locator('#sizeField')).toBeHidden();
  await expect(page.locator('#solveBtnLabel')).toHaveText('Solve 4x4x4');
  await expect(page.locator('#solveBtn')).toBeEnabled();

  await expect(page.locator('.method-tab')).toHaveCount(2);
  await expect(page.locator('.method-tab[data-method="reduction"]')).toHaveClass(/active/);
  await expect(page.locator('.method-tab[data-method="reduction"] .beta-badge')).toHaveCount(0);
  await expect(page.locator('.method-tab[data-method="yau"] .beta-badge')).toHaveCount(1);
  await expect(page.locator('.method-tab[data-method="yau"]')).toHaveAttribute('data-beta', 'true');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'Centres',
    'Edge pairing',
    '3x3x3 stage',
  ]);
  await expect(page.locator('#planMeta')).toHaveText('3 stages');
  await expect(page.locator('#optCubeParity')).toBeVisible();
  await expect(page.locator('#optCubeMetric')).toBeVisible();
  await expect(page.locator('#optCubeOptimalMode')).toBeVisible();
  await expect(page.locator('#optCubeLlPlan')).toBeHidden();

  // Yau is the remaining beta 4x4 method and exposes parity handling only.
  await page.locator('.method-tab[data-method="yau"]').click();
  await expect(page.locator('.method-tab[data-method="yau"]')).toHaveClass(/active/);
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'First two centres',
    'Cross edges',
    'Remaining centres',
    'Edge pairing',
    '3x3x3 stage',
  ]);
  await expect(page.locator('#planMeta')).toHaveText('5 stages');
  await expect(page.locator('#optCubeParity')).toBeVisible();
  await expect(page.locator('#optCubeMetric')).toBeHidden();
  await expect(page.locator('#optCubeOptimalMode')).toBeHidden();
  await expect(page.locator('#optCubeLlPlan')).toBeHidden();
  await expect(page.locator('#cubeOptionsArea')).toBeVisible();

  await page.locator('#scrambleInput').fill('U');
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  expect(await faceletLength(page)).toBe(96);
  await page.locator('#solveBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');
  await expect(page.locator('.result-summary .beta-badge')).toHaveCount(1);
  await expect(page.locator('.stage-card .stage-name')).toHaveText([
    'First two centres',
    'Cross edges',
    'Remaining centres',
    'Edge pairing',
    '3x3x3 stage',
  ]);
  await page.locator('#resetCubeBtn').click();
  await expect(page.locator('#resultContent')).toBeHidden();

  // Reduction stop-after returns a verified truncated prefix.
  await page.locator('.method-tab[data-method="reduction"]').click();
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'Centres',
    'Edge pairing',
    '3x3x3 stage',
  ]);
  await page.locator('#scrambleInput').fill('Rw U');
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await page.locator('#stopAfterSelect').selectOption('centers');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText(['Centres']);
  await expect(page.locator('#planMeta')).toHaveText('Stopped after Centres');
  await page.locator('#solveBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('.verified-badge')).toContainText('Verified partial solve');
  await expect(page.locator('.result-headline')).toHaveText('Stopped after Centres');
  await expect(page.locator('#resultMeta')).toHaveText('Partial plan · verified');
  await expect(page.locator('.stage-card .stage-name')).toHaveText(['Centres']);
  await expect(page.locator('.partial-note')).toContainText('Stop after');

  // Single-stage centres verifies its own goal and reports a partial result.
  await page.locator('#resetCubeBtn').click();
  await page.locator('#scrambleInput').fill('Rw U');
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await page.locator('#singleStageSelect').selectOption('centers');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText(['Centres']);
  await expect(page.locator('#planMeta')).toHaveText('Single stage');
  await page.locator('#solveBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('.verified-badge')).toContainText('Verified stage solve');
  await expect(page.locator('.result-headline')).toHaveText('Stage solved: Centres');
  await expect(page.locator('.partial-note')).toContainText('Single-stage');
  await expect(page.locator('.stage-card .stage-name')).toHaveText(['Centres']);

  // Single-stage 3x3x3 on a scrambled 4x4 fails the centres precondition.
  await page.locator('#resetCubeBtn').click();
  await page.locator('#scrambleInput').fill('Rw U');
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await page.locator('#singleStageSelect').selectOption('three_by_three');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText(['3x3x3 stage']);
  await page.locator('#solveBtn').click();
  await expect(page.locator('.result-error')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('.result-error')).toContainText('precondition');
  await expect(page.locator('#progressStatus')).toHaveText('Failed');
  await expect(page.locator('#solveBtn')).toBeEnabled();

  // Parity handling is passed through to the reduction solver.
  await page.locator('#singleStageSelect').selectOption('');
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'Centres',
    'Edge pairing',
    '3x3x3 stage',
  ]);
  await page.locator('label[for="cubeParityToggle"]').click();
  await expect(page.locator('#cubeParityToggle')).not.toBeChecked();
  await page.locator('#resetCubeBtn').click();
  await page.locator('#scrambleInput').fill('R U F2');
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await page.locator('#solveBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');

  await page.locator('#scrambleInput').fill('R U 2R F2');
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await page.locator('#solveBtn').click();
  await expect(page.locator('.result-error')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('.result-error')).toContainText('parity handling is disabled');
  await expect(page.locator('#progressStatus')).toHaveText('Failed');
  await expect(page.locator('#solveBtn')).toBeEnabled();
});

test('NxN size controls, options, random scramble, state input and solve', async ({ page }) => {
  await openApp(page);
  await page.locator('#puzzleSelect').selectOption('nxn');
  await expect(page.locator('#cubeHeading')).toHaveText('Interactive NxNxN');
  await expect(page.locator('#puzzleStatusBadge')).toHaveText('Implemented');
  await expect(page.locator('#puzzleMeta')).toContainText('6*N*N facelets in URFDLB order');
  await expect(page.locator('#sizeField')).toBeVisible();
  await expect(page.locator('label[for="cubeSizeInput"]')).toHaveText('Big cube size N');
  await expect(page.locator('#bigCubePresets [data-cube-size]')).toHaveCount(6);
  await expect(page.locator('#bigCubePresets [data-cube-size="5"]')).toHaveAttribute('aria-pressed', 'true');
  await expect(page.locator('#cubeSizeInput')).toHaveValue('5');
  await expect(page.locator('#stateInputHint')).toHaveText('150 characters · canonical state');
  await expect(page.locator('#faceletInput')).toHaveValue(solvedCubeStateForTest(5));
  await expect(page.locator('#stateStatus')).toContainText('Solved cube');
  await expect(page.locator('#solveBtnLabel')).toHaveText('Solve NxNxN');
  await expect(page.locator('#solveBtn')).toBeEnabled();

  await expect(page.locator('.method-tab')).toHaveCount(3);
  await expect(page.locator('.method-tab[data-method="reduction"]')).toHaveClass(/active/);
  await expect(page.locator('.method-tab[data-method="reduction"] .beta-badge')).toHaveCount(0);
  await expect(page.locator('.method-tab[data-method="yau"] .beta-badge')).toHaveCount(1);
  await expect(page.locator('.method-tab[data-method="beginner"] .beta-badge')).toHaveCount(0);
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'Centres',
    'Edge pairing',
    'Reduced 3x3x3 stage',
  ]);
  await expect(page.locator('#planMeta')).toHaveText('3 stages');
  await expect(page.locator('#optCubeParity')).toBeVisible();
  await expect(page.locator('#optCubeMetric')).toBeVisible();
  await expect(page.locator('#optCubeOptimalMode')).toBeVisible();
  await expect(page.locator('#optCubeLlPlan')).toBeHidden();

  // Size validation rejects invalid and browser-hostile sizes without changing state.
  await page.locator('#cubeSizeInput').fill('1');
  await page.locator('#cubeSizeInput').press('Enter');
  await expect(page.locator('#sizeError')).toBeVisible();
  await expect(page.locator('#sizeError')).toContainText('greater than or equal to 2');
  await expect(page.locator('#cubeSizeInput')).toHaveAttribute('aria-invalid', 'true');
  expect(await faceletLength(page)).toBe(150);

  await page.locator('#cubeSizeInput').fill('1001');
  await page.locator('#cubeSizeInput').press('Enter');
  await expect(page.locator('#sizeError')).toBeVisible();
  await expect(page.locator('#sizeError')).toContainText('between 2 and 1000');
  expect(await faceletLength(page)).toBe(150);

  await page.locator('#cubeSizeInput').fill('4');
  await page.locator('#cubeSizeInput').press('Enter');
  await expect(page.locator('#sizeError')).toBeHidden();
  await expect(page.locator('#stateInputHint')).toHaveText('96 characters · canonical state');
  await expect.poll(() => faceletLength(page)).toBe(96);
  await expect(page.locator('#faceletInput')).toHaveValue(solvedCubeStateForTest(4));
  await expect(page.locator('#stateStatus')).toContainText('Solved cube');

  // Canonical state validation and application.
  await page.locator('.facelet-details summary').click();
  await page.locator('#faceletInput').fill('A'.repeat(96));
  await page.locator('#applyFaceletBtn').click();
  await expect(page.locator('#faceletError')).not.toHaveText('');
  await expect(page.locator('#stateStatus')).toContainText('Solved cube');
  await page.locator('#faceletInput').fill(solvedCubeStateForTest(4));
  await page.locator('#applyFaceletBtn').click();
  await expect(page.locator('#faceletError')).toHaveText('');
  await expect(page.locator('#stateStatus')).toContainText('Custom facelet state');
  await expect(page.locator('#stateMeta')).toHaveText('facelets');

  await page.locator('#scrambleInput').fill("R U Rw' 2R2");
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#scrambleError')).toBeHidden();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await expect(page.locator('#stateMeta')).toHaveText('4-move scramble');
  expect(await faceletLength(page)).toBe(96);
  await page.locator('#solveBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('.verified-badge')).toContainText('Verified solution');
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');
  await expect(page.locator('#resultMeta')).toContainText('moves · verified');
  await expect(page.locator('.stage-card .stage-name')).toHaveText([
    'Centres',
    'Edge pairing',
    'Reduced 3x3x3 stage',
  ]);
  const total = Number((await page.locator('#playbackCounter').innerText()).split('/')[1].trim());
  expect(total).toBeGreaterThan(0);
  await page.locator('#playbackScrubber').evaluate((el: HTMLInputElement, max: string) => {
    el.value = max;
    el.dispatchEvent(new Event('input', { bubbles: true }));
  }, String(total));
  await expect(page.locator('#playbackStage')).toHaveText('Puzzle solved');

  // Random scramble uses the size-aware engine API and solves end to end.
  await page.locator('#randomScrambleBtn').click();
  await expect(page.locator('#scrambleInput')).not.toHaveValue('');
  await expect(page.locator('#stateStatus')).toContainText('Random scramble applied');
  await expect(page.locator('#stateMeta')).toContainText(/-move scramble/);
  expect(await faceletLength(page)).toBe(96);
  await page.locator('#solveBtn').click();
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');
  await expect(page.locator('#resultMeta')).toContainText('moves · verified');

  // NxN method-specific option visibility and plans.
  await page.locator('.method-tab[data-method="yau"]').click();
  await expect(page.locator('.method-tab[data-method="yau"]')).toHaveClass(/active/);
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'First two centres',
    'Cross edges',
    'Remaining centres',
    'Edge pairing',
    '3x3x3 stage',
  ]);
  await expect(page.locator('#planMeta')).toHaveText('5 stages');
  await expect(page.locator('#optCubeParity')).toBeVisible();
  await expect(page.locator('#optCubeMetric')).toBeHidden();
  await expect(page.locator('#optCubeOptimalMode')).toBeHidden();
  await expect(page.locator('#optCubeLlPlan')).toBeHidden();
  await expect(page.locator('#cubeOptionsArea')).toBeVisible();

  await page.locator('.method-tab[data-method="beginner"]').click();
  await expect(page.locator('.method-tab[data-method="beginner"]')).toHaveClass(/active/);
  await expect(page.locator('#planStages .plan-step-name')).toHaveText([
    'Centres',
    'Edge pairing',
    '3x3x3 stage',
  ]);
  await expect(page.locator('#planMeta')).toHaveText('3 stages');
  await expect(page.locator('#cubeOptionsArea')).toBeHidden();
  await expect(page.locator('#sizeField')).toBeVisible();

  // The selected NxN size is part of the per-puzzle snapshot.
  await page.locator('#puzzleSelect').selectOption('3x3');
  await expect(page.locator('#cubeHeading')).toHaveText('Interactive cube');
  await expect(page.locator('#sizeField')).toBeHidden();
  await page.locator('#puzzleSelect').selectOption('nxn');
  await expect(page.locator('#cubeHeading')).toHaveText('Interactive NxNxN');
  await expect(page.locator('#cubeSizeInput')).toHaveValue('4');
  await expect(page.locator('#stateInputHint')).toHaveText('96 characters · canonical state');
  expect(await faceletLength(page)).toBe(96);
});

test('big cube selector entries and size presets work for 5x5 through 10x10+', async ({ page }) => {
  await openApp(page);
  const select = page.locator('#puzzleSelect');
  await select.selectOption('nxn:7');
  await expect(page.locator('#cubeHeading')).toHaveText('Interactive NxNxN');
  await expect(select).toHaveValue('nxn:7');
  await expect(page.locator('#cubeSizeInput')).toHaveValue('7');
  await expect(page.locator('#stateInputHint')).toHaveText('294 characters · canonical state');
  await expect(page.locator('#faceletInput')).toHaveValue(solvedCubeStateForTest(7));
  await expect(page.locator('#bigCubePresets [data-cube-size="7"]')).toHaveAttribute('aria-pressed', 'true');

  // A 7x7x7 big cube solves and verifies through the size-aware worker.
  await page.locator('#scrambleInput').fill("R U Rw' 2R");
  await page.locator('#applyScrambleBtn').click();
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await page.locator('#solveBtn').click();
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');
  await expect(page.locator('.verified-badge')).toContainText('Verified solution');

  // Quick preset buttons switch the big-cube size and reset to solved.
  await page.locator('#bigCubePresets [data-cube-size="6"]').click();
  await expect(page.locator('#cubeSizeInput')).toHaveValue('6');
  await expect(select).toHaveValue('nxn:6');
  await expect(page.locator('#stateInputHint')).toHaveText('216 characters · canonical state');
  await expect.poll(() => faceletLength(page)).toBe(216);
  await expect(page.locator('#bigCubePresets [data-cube-size="6"]')).toHaveAttribute('aria-pressed', 'true');
  await expect(page.locator('#stateStatus')).toContainText('Solved cube');

  // Direct 10x10x10 selector entry.
  await select.selectOption('nxn:10');
  await expect(page.locator('#cubeSizeInput')).toHaveValue('10');
  await expect(page.locator('#stateInputHint')).toHaveText('600 characters · canonical state');
  await expect.poll(() => faceletLength(page)).toBe(600);
  await expect(page.locator('#faceletInput')).toHaveValue(solvedCubeStateForTest(10));

  // Arbitrary custom sizes beyond the preset list still work.
  await page.locator('#cubeSizeInput').fill('12');
  await page.locator('#cubeSizeInput').press('Enter');
  await expect(select).toHaveValue('nxn');
  await expect(page.locator('#stateInputHint')).toHaveText('864 characters · canonical state');
  await expect.poll(() => faceletLength(page)).toBe(864);
  await expect(page.locator('#stateStatus')).toContainText('Solved cube');

  // Switching away and back through a preset works.
  await select.selectOption('3x3');
  await expect(page.locator('#sizeField')).toBeHidden();
  await select.selectOption('nxn:5');
  await expect(page.locator('#cubeSizeInput')).toHaveValue('5');
  await expect(page.locator('#stateInputHint')).toHaveText('150 characters · canonical state');
});

test('big cube scramble/solve races, unapplied scrambles and replay visibility', async ({ page }) => {
  await openApp(page);
  await page.locator('#puzzleSelect').selectOption('nxn:5');
  await expect(page.locator('#solveBtn')).toBeEnabled();

  // Random scramble + immediate Solve must wait for the scramble and then solve it,
  // instead of solving the previous solved input and reporting zero moves.
  await page.evaluate(() => {
    document.querySelector<HTMLButtonElement>('#randomScrambleBtn')?.click();
    document.querySelector<HTMLButtonElement>('#solveBtn')?.click();
  });
  await expect(page.locator('#resultContent')).toBeVisible({ timeout: 30_000 });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('#stateStatus')).toContainText('Random scramble applied');
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');
  await expect(page.locator('.solution-block .solution-text')).not.toContainText('No moves needed');
  await expect(page.locator('#playbackBar')).toBeVisible();
  expect(Number(await page.locator('#playbackScrubber').getAttribute('max'))).toBeGreaterThan(0);

  // The completed result (move list + play controls) scrolls into view.
  await expect
    .poll(async () =>
      page.locator('#resultsSection').evaluate((el) => {
        const r = el.getBoundingClientRect();
        return r.top < window.innerHeight && r.bottom > 0;
      }),
    )
    .toBe(true);

  // Playing from the result scrolls the 3D cube back into view and advances moves.
  await page.locator('.solution-block .solution-actions .btn').first().click();
  await expect
    .poll(async () =>
      page.locator('#cubeViewport').evaluate((el) => {
        const r = el.getBoundingClientRect();
        return r.top < window.innerHeight && r.bottom > 0;
      }),
    )
    .toBe(true);
  await expect
    .poll(async () => {
      const text = (await page.locator('#playbackCounter').textContent()) ?? '0 / 0';
      return Number(text.split('/')[0].trim());
    })
    .toBeGreaterThan(0);
  await page.locator('#playPauseBtn').click();

  // Typing a scramble and pressing Solve directly applies the scramble first.
  await page.locator('#puzzleSelect').selectOption('nxn:6');
  await expect(page.locator('#solveBtn')).toBeEnabled();
  await page.locator('#scrambleInput').fill("R U Rw' 2R");
  await page.locator('#solveBtn').click();
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');
  await expect(page.locator('.solution-block .solution-text')).not.toContainText('No moves needed');
  await expect(page.locator('#playbackBar')).toBeVisible();

  // Apply followed immediately by Solve chains cleanly too.
  await page.locator('#puzzleSelect').selectOption('nxn:5');
  await expect(page.locator('#solveBtn')).toBeEnabled();
  await page.locator('#scrambleInput').fill("R U Rw' 2R");
  await page.evaluate(() => {
    document.querySelector<HTMLButtonElement>('#applyScrambleBtn')?.click();
    document.querySelector<HTMLButtonElement>('#solveBtn')?.click();
  });
  await expect(page.locator('#progressStatus')).toHaveText('Done', { timeout: 30_000 });
  await expect(page.locator('#stateStatus')).toContainText('Scramble applied');
  await expect(page.locator('.result-headline')).toHaveText('Full puzzle solved');
  await expect(page.locator('.solution-block .solution-text')).not.toContainText('No moves needed');
  expect(Number(await page.locator('#playbackScrubber').getAttribute('max'))).toBeGreaterThan(0);
});
