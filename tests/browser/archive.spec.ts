import { test, expect, type Page } from '@playwright/test';
import type { Catalog } from '../../web/types';

async function visibleGeometry(page: Page) {
  await expect(page.locator('#schematic-viewer')).toHaveAttribute('data-state', 'ready');
  await expect.poll(() => page.locator('#schematic-viewer canvas').evaluate((canvas: HTMLCanvasElement) => {
    const copy = document.createElement('canvas'); copy.width = canvas.width; copy.height = canvas.height;
    const context = copy.getContext('2d')!; context.drawImage(canvas, 0, 0);
    const pixels = context.getImageData(0, 0, copy.width, copy.height).data;
    let geometry = 0;
    for (let i = 0; i < pixels.length; i += 4) {
      if (pixels[i + 3] > 0 && Math.abs(pixels[i] - 17) + Math.abs(pixels[i + 1] - 24) + Math.abs(pixels[i + 2] - 32) > 80) geometry++;
    }
    return geometry;
  })).toBeGreaterThan(1000);
}

test('catalog, Rust filters, thumbnails, and versioned files load from static hosting', async ({ page, request }) => {
  const response = await request.get('/catalog.json'); expect(response.ok()).toBeTruthy();
  expect(response.headers()['cross-origin-embedder-policy']).toBe('require-corp');
  const { machines } = await response.json(); expect(machines.length).toBeGreaterThanOrEqual(5);
  await page.goto('/'); await page.waitForFunction(() => window.fmdbState?.ready);
  await expect(page.locator('.machine-card')).toHaveCount(machines.length);
  const ids = await page.evaluate(() => window.fmdbFilterIds!('{ movement_modes: { some: { cycle_gt: { lte: 12 } } } }'));
  expect(ids.length).toBeGreaterThanOrEqual(3);
  for (const machine of machines) {
    expect((await request.get(machine.thumbnail_url)).headers()['content-type']).toBe('image/webp');
    expect((await request.get(machine.original_url)).ok()).toBeTruthy();
    expect((await request.get(machine.viewer_url)).ok()).toBeTruthy();
    for (const capability of machine.exports) expect((await request.get(capability.url)).ok()).toBeTruthy();
  }
  expect((await request.get('/source.zip')).ok()).toBeTruthy();
});

test('catalog sorting uses creation dates, block counts, and fastest movement modes', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machine = catalog.machines[0];
  const mode = (x: number, z: number, cycle_gt: number) => ({ x, y: 0, z, cycle_gt, transformation_mask: 1 });
  const machines = [
    { ...machine, id: 1, creation_date: null, block_count: 9, size_x: 3, size_y: 3, size_z: 3, movement_modes: [] },
    { ...machine, id: 2, creation_date: 0, block_count: 6, size_x: 8, size_y: 8, size_z: 8, movement_modes: [mode(1, 0, 20), mode(1, -1, 10)] },
    { ...machine, id: 3, creation_date: 100, block_count: 7, size_x: 7, size_y: 1, size_z: 1, movement_modes: [mode(3, 0, 20)] },
    { ...machine, id: 4, creation_date: null, block_count: 6, size_x: 6, size_y: 1, size_z: 1, movement_modes: [mode(1, 0, 20)] },
  ];
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/');
  const sort = page.getByRole('combobox', { name: 'Sort by' });
  const cards = page.locator('.machine-card .eyebrow');
  const expectOrder = (ids: number[]) => expect(cards).toHaveText(ids.map(id => `FM / 000${id}`));
  await expect(sort).toHaveValue('archive');
  await expectOrder([1, 2, 3, 4]);

  const orders: [string, number[]][] = [
    ['date-desc', [3, 2, 1, 4]],
    ['date-asc', [2, 3, 1, 4]],
    ['size-desc', [1, 3, 2, 4]],
    ['size-asc', [2, 4, 3, 1]],
    ['speed-desc', [2, 3, 4, 1]],
    ['speed-asc', [4, 3, 2, 1]],
  ];
  for (const [option, ids] of orders) {
    await sort.selectOption(option);
    await expectOrder(ids);
  }

  await page.getByRole('textbox', { name: 'Filter the archive' }).fill('{ block_count: { lte: 7 } }');
  await page.getByRole('button', { name: 'Apply filter' }).click();
  await expectOrder([4, 3, 2]);
  await sort.selectOption('archive');
  await expectOrder([2, 3, 4]);
});

test('card navigation and browser history preserve the filter', async ({ page }) => {
  const errors: string[] = []; page.on('pageerror', error => errors.push(error.message));
  await page.goto('/'); await page.waitForFunction(() => window.fmdbState?.ready);
  await page.locator('#filter-input').fill('{ block_count: { lte: 7 } }'); await page.getByRole('button', { name: 'Apply filter', exact: true }).click();
  const before = await page.evaluate(() => window.fmdbState!.visibleIds);
  await page.locator('.card-open').first().click(); await visibleGeometry(page);
  await page.goBack(); await expect(page.locator('#filter-input')).toHaveValue('{ block_count: { lte: 7 } }');
  expect(await page.evaluate(() => window.fmdbState!.visibleIds)).toEqual(before);
  await expect(page.locator('#schematic-viewer')).toHaveCount(0);
  await page.goForward(); await visibleGeometry(page); expect(errors).toEqual([]);
});

test('invalid filters preserve the last successful results', async ({ page }) => {
  await page.goto('/'); await page.waitForFunction(() => window.fmdbState?.ready);
  await page.locator('#filter-input').fill('{ block_count: { lte: 7 } }'); await page.locator('#filter-input').press('ControlOrMeta+Enter');
  await expect(page.locator('.machine-card')).toHaveCount(3);
  const before = await page.evaluate(() => window.fmdbState!.visibleIds);
  await page.locator('#filter-input').fill('{ unknown_field: { eq: 1 } }'); await page.getByRole('button', { name: 'Apply filter', exact: true }).click();
  await expect(page.locator('#filter-error')).toContainText('unknown filter field');
  expect(await page.evaluate(() => window.fmdbState!.visibleIds)).toEqual(before);
});

test('a missing preview has an actionable retry and leaves downloads available', async ({ page }) => {
  let fail = true;
  await page.route('**/viewer.litematic', route => fail ? route.fulfill({ status: 404, body: 'Missing' }) : route.continue());
  await page.goto('/?id=3'); await expect(page.locator('#viewer-message')).toContainText('3D preview is unavailable');
  const original = page.waitForEvent('download'); await page.getByRole('link', { name: 'Download original file', exact: true }).click();
  expect((await original).suggestedFilename()).toBe('test_engine_2.schematic');
  fail = false; await page.getByRole('button', { name: 'Retry preview' }).click(); await visibleGeometry(page);
});

test('missing IDs and narrow screens have readable DOM content', async ({ page }) => {
  await page.setViewportSize({ width: 390, height: 844 }); await page.goto('/?id=999999999');
  await expect(page.getByRole('heading', { name: 'Machine not found' })).toBeVisible();
  await page.getByRole('link', { name: 'All machines' }).click();
  await expect(page.getByRole('heading', { name: 'A collection in motion.' })).toBeVisible();
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(390);
});

test('actual 3D geometry survives desktop-to-mobile resizing', async ({ page }) => {
  await page.goto('/?id=3'); await visibleGeometry(page);
  const geometryRatio = () => page.locator('#schematic-viewer canvas').evaluate((canvas: HTMLCanvasElement) => {
    const copy = document.createElement('canvas'); copy.width=canvas.width; copy.height=canvas.height;
    const context=copy.getContext('2d')!; context.drawImage(canvas,0,0);
    const p=context.getImageData(0,0,copy.width,copy.height).data;
    let left=copy.width,right=0,top=copy.height,bottom=0;
    for(let y=0;y<copy.height;y++)for(let x=0;x<copy.width;x++){
      const i=(y*copy.width+x)*4;
      if(Math.abs(p[i]-17)+Math.abs(p[i+1]-24)+Math.abs(p[i+2]-32)>80){left=Math.min(left,x);right=Math.max(right,x);top=Math.min(top,y);bottom=Math.max(bottom,y);}
    }
    return (right-left)/(bottom-top);
  });
  const originalRatio = await geometryRatio();
  await page.setViewportSize({ width: 390, height: 844 }); await visibleGeometry(page);
  await expect.poll(() => page.evaluate(() => {
    const panel = document.querySelector('#schematic-viewer')!.getBoundingClientRect();
    const canvas = document.querySelector('#schematic-viewer canvas')!.getBoundingClientRect();
    const bitmap = document.querySelector<HTMLCanvasElement>('#schematic-viewer canvas')!;
    return panel.right <= 390 && Math.abs(canvas.width - panel.width) < 1 && Math.abs(canvas.height - panel.height) < 1
      && bitmap.width === Math.round(panel.width) && bitmap.height === Math.round(panel.height);
  })).toBe(true);
  await expect.poll(async () => Math.abs(await geometryRatio() - originalRatio)).toBeLessThan(0.03);
});

test('version and format selectors start real export downloads', async ({ page }) => {
  await page.goto('/?id=3'); await expect(page.locator('#download-export')).toBeVisible();
  await page.getByLabel('Minecraft version', { exact: true }).selectOption('1.20.4');
  await page.getByLabel('File format', { exact: true }).selectOption('schem');
  const modern = page.waitForEvent('download'); await page.locator('#download-export').click();
  expect((await modern).suggestedFilename()).toBe('test_engine_2-1.20.4.schem');
  await page.getByLabel('Minecraft version', { exact: true }).selectOption('1.12.2');
  await expect(page.locator('#export-format option')).toHaveCount(1);
  const legacy = page.waitForEvent('download'); await page.locator('#download-export').click();
  expect((await legacy).suggestedFilename()).toBe('test_engine_2-1.12.2.litematic');
});

test('high-DPI displays render real geometry and orbit controls change the image', async ({ browser }) => {
  const context = await browser.newContext({ viewport: { width: 1280, height: 960 }, deviceScaleFactor: 2 });
  try {
    const page = await context.newPage(); await page.goto('http://127.0.0.1:4173/?id=3'); await visibleGeometry(page);
    const canvas = page.locator('#schematic-viewer canvas'), before = await canvas.screenshot();
    const box = (await canvas.boundingBox())!;
    await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2); await page.mouse.down();
    await page.mouse.move(box.x + box.width / 2 + 120, box.y + box.height / 2 + 50, { steps: 12 }); await page.mouse.up();
    await expect.poll(async () => (await canvas.screenshot()).equals(before)).toBe(false);
  } finally { await context.close(); }
});

test('catalog failures show a reload action', async ({ page }) => {
  await page.route('**/catalog.json', route => route.fulfill({ status: 500, body: 'Unavailable' }));
  await page.goto('/'); await expect(page.locator('#startup')).toContainText('could not be loaded');
  await expect(page.getByRole('button', { name: 'Reload archive' })).toBeVisible();
});
