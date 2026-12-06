import { test, expect } from '@playwright/test';

test('catalog, filter evaluator, and versioned files load from static hosting', async ({ page, request }) => {
  const thumbnails = new Set<string>();
  page.on('requestfinished', request => { if (request.url().endsWith('/thumbnail.webp')) thumbnails.add(request.url()); });
  const response = await request.get('/catalog.json');
  expect(response.ok()).toBeTruthy();
  expect(response.headers()['cross-origin-embedder-policy']).toBe('require-corp');
  const catalog = await response.json();
  expect(catalog.machines.length).toBeGreaterThanOrEqual(2);
  await page.goto('/');
  await page.waitForFunction(() => window.fmdbState?.ready);
  await expect.poll(() => thumbnails.size).toBe(catalog.machines.length);
  const ids = await page.evaluate(() => window.fmdbFilterIds!('{ movement_modes: { some: { cycle_gt: { lte: 12 } } } }'));
  expect(ids.length).toBeGreaterThanOrEqual(2);
  const unknown = await page.evaluate(() => window.fmdbFilterIds!('{ authors: { every: { dc_username: { eq: "unknown" } } } }'));
  expect(unknown.length).toBeGreaterThanOrEqual(2);
  for (const machine of catalog.machines) {
    expect((await request.get(machine.thumbnail_url)).headers()['content-type']).toBe('image/webp');
    expect((await request.get(machine.original_url)).ok()).toBeTruthy();
    expect((await request.get(machine.viewer_url)).ok()).toBeTruthy();
    expect(machine.exports.length).toBeGreaterThan(0);
    for (const capability of machine.exports) expect((await request.get(capability.url)).ok()).toBeTruthy();
  }
  expect((await request.get('/source.zip')).ok()).toBeTruthy();
});

test('grid card navigation and browser history preserve the archive', async ({ page }) => {
  const errors: string[] = []; page.on('pageerror', error => errors.push(error.message));
  await page.goto('/');
  await page.waitForFunction(() => window.fmdbState?.ready);
  const first = await page.evaluate(() => window.fmdbState!.visibleIds[0]);
  await page.locator('#app-canvas').click({ position: { x: 160, y: 520 } });
  await expect.poll(() => page.evaluate(() => window.fmdbState?.route)).toBe(String(first));
  await expect(page.locator('#schematic-viewer')).toBeVisible();
  await expect.poll(() => page.evaluate(() => window.fmdbState?.viewerStatus)).toBe('');
  await page.goBack();
  await expect.poll(() => page.evaluate(() => window.fmdbState?.route)).toBe('');
  await expect(page.locator('#schematic-viewer')).toBeHidden();
  await page.goForward();
  await expect.poll(() => page.evaluate(() => window.fmdbState?.route)).toBe(String(first));
  expect(errors).toEqual([]);
});

test('invalid filters keep the previous grid results', async ({ page }) => {
  await page.goto('/'); await page.waitForFunction(() => window.fmdbState?.ready);
  await page.locator('#app-canvas').click({ position: { x: 160, y: 265 } });
  await page.keyboard.press('ControlOrMeta+A');
  await page.keyboard.insertText('{ block_count: { lte: 7 } }');
  await page.keyboard.press('ControlOrMeta+Enter');
  await expect.poll(() => page.evaluate(() => window.fmdbState?.visibleIds.length)).toBe(2);
  const before = await page.evaluate(() => window.fmdbState!.visibleIds);
  await page.locator('#app-canvas').click({ position: { x: 160, y: 265 } });
  await page.keyboard.press('ControlOrMeta+A');
  await page.keyboard.insertText('{ unknown_field: { eq: 1 } }');
  await page.keyboard.press('ControlOrMeta+Enter');
  await expect.poll(() => page.evaluate(() => window.fmdbState?.filterError)).toContain('unknown filter field');
  expect(await page.evaluate(() => window.fmdbState!.visibleIds)).toEqual(before);
});

test('viewer failures leave original files downloadable', async ({ page, request }) => {
  const { machines } = await (await request.get('/catalog.json')).json();
  await page.route('**/viewer.litematic', route => route.fulfill({ status: 404, body: 'Missing' }));
  await page.goto(`/?id=${machines[0].id}`);
  await expect(page.locator('#viewer-message')).toContainText('3D preview is unavailable');
  expect((await request.get(machines[0].original_url)).ok()).toBeTruthy();
});

test('missing IDs and narrow screens render without errors', async ({ page }) => {
  const errors: string[] = []; page.on('pageerror', error => errors.push(error.message));
  await page.setViewportSize({ width: 390, height: 844 });
  await page.goto('/?id=999999999'); await page.waitForFunction(() => window.fmdbState?.ready);
  await expect(page.locator('#schematic-viewer')).toBeHidden();
  await page.goto('/'); await page.waitForFunction(() => window.fmdbState?.ready);
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(390);
  expect(errors).toEqual([]);
});

test('viewer canvas remains inside its panel after desktop-to-mobile resizing', async ({ page, request }) => {
  const { machines } = await (await request.get('/catalog.json')).json();
  await page.goto(`/?id=${machines[0].id}`);
  await page.waitForFunction(() => window.fmdbState?.ready && window.fmdbState.viewerStatus === '' && document.querySelector('#schematic-viewer canvas'));
  await page.setViewportSize({ width: 390, height: 844 });
  await expect.poll(() => page.evaluate(() => {
    const panel = document.querySelector('#schematic-viewer')!.getBoundingClientRect();
    const canvas = document.querySelector('#schematic-viewer canvas')!.getBoundingClientRect();
    return panel.right <= 390 && Math.abs(canvas.width-panel.width)<1 && Math.abs(canvas.height-panel.height)<1;
  })).toBe(true);
});

test('the export button starts a real browser download', async ({ page }) => {
  await page.goto('/?id=3');
  await page.waitForFunction(() => window.fmdbState?.ready && window.fmdbState.viewerStatus === '' && document.querySelector('#schematic-viewer canvas'));
  const download = page.waitForEvent('download');
  await page.locator('#app-canvas').click({ position: { x: 776, y: 827 } });
  expect((await download).suggestedFilename()).toMatch(/1\.12\.2\.litematic$/);
});

test('catalog failures show an actionable load error', async ({ page }) => {
  await page.route('**/catalog.json', route => route.fulfill({ status: 500, body: 'Unavailable' }));
  await page.goto('/');
  await expect(page.locator('#startup')).toContainText('could not be loaded');
});
