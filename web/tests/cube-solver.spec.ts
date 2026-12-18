import { test, expect, type Page } from '@playwright/test';

const SCRAMBLE = "R U R' U' F2 L D B' R2 U2";
const SCRAMBLED_FACELETS = 'UDRUUBFLBDLBURLBRLUDRUFRRBDDULDDFFRDLFRDLLUBFUFBFBRFBL';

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
