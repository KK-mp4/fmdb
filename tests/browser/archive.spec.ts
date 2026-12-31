import { test, expect, type Page } from '@playwright/test';
import { createHash } from 'node:crypto';
import type { AssumedMcjeVersionSupport, Designer, Catalog } from '../../web/types';
import { expectProgrammerArtTextures, expectVanillaTweaksModels } from './resource-pack';
import { expectMinecart } from './entities';

test('machine 863 renders its saved minecart in the production viewer', async ({ page }) => {
  await expectMinecart(page);
});

test('machine pages display their saved description when present', async ({ page }) => {
  await page.goto('/?id=21');
  await expect(page.locator('.detail-heading .detail-description')).toHaveText(
    'This design was found with a brute force search and it is the only slimeless engine with one activation that works with just 2 pistons',
  );

  await page.goto('/?id=20');
  await expect(page.locator('.detail-heading')).toBeVisible();
  await expect(page.locator('.detail-description')).toHaveCount(0);
});

test('machine details show saved starting sequences and their steps', async ({ page }) => {
  const startup = page.getByRole('region', { name: 'Starting sequence' });
  await page.goto('/?id=1298');
  const downloads = page.getByRole('region', { name: 'Export machine' });
  const options = downloads.locator('.export-options');
  await expect(options).toHaveJSProperty('open', false);
  await expect(downloads.locator('.export-options ~ .starting-sequence')).toBeVisible();
  await downloads.getByText('Download machine', { exact: true }).click();
  await expect(options).toHaveJSProperty('open', true);
  await expect(startup).toBeVisible();
  await expect(startup.getByRole('heading', { level: 3 })).toHaveText(['Sequence 1', 'Sequence 2', 'Sequence 3', 'Sequence 4']);
  await expect(startup.getByRole('list')).toHaveCount(4);
  await expect(startup.getByRole('listitem')).toHaveText([
    'Tick 0 · Power (3, 2, 2) for 1 game tick',
    'Tick 0 · Power (4, 2, 3) for 1 game tick',
    'Tick 0 · Power (3, 2, 4) for 1 game tick',
    'Tick 0 · Power (2, 2, 3) for 1 game tick',
  ]);

  await page.goto('/?id=1360');
  await expect(startup.getByRole('listitem')).toHaveText([
    'Tick 0 · Update block at (4, 3, 4)',
    'Tick 10 · Update block at (1, 3, 4)',
    'Tick 20 · Update block at (0, 3, 6)',
  ]);

  await page.goto('/?id=987');
  await expect(startup.getByRole('listitem')).toHaveText(['Tick 0 · Zero-tick power pulse at (1, 1, 0)']);

  await page.goto('/?id=1509');
  await expect(startup.getByRole('listitem')).toHaveText(['Tick 0 · Update block at (0, 1, 2)']);
});

test('previews, stats, and exports use the active build and the original download preserves the submitted file', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const optimized = catalog.machines.find(machine => machine.id === 1509)!;
  expect(optimized.optimized).toBe(true);
  expect(optimized.thumbnail_url).toBe('/files/1509/optimized/thumbnail.webp');
  const preview = page.waitForResponse(response => new URL(response.url()).pathname === optimized.viewer_url && response.ok());
  await page.goto('/?id=1509');
  await preview;
  await expect(page.locator('#schematic-viewer')).toHaveAttribute('data-state', 'ready');
  await expect(page.locator('.viewer-caption')).toContainText('Optimized schematic');
  await expect(page.getByText('Pinhole size · 19 blocks', { exact: true })).toBeVisible();
  await page.getByText('Download machine', { exact: true }).click();
  const versioned = page.getByRole('link', { name: 'Download Java 1.20.4 .litematic', exact: true });
  await expect(versioned).toHaveAttribute('href', '/files/1509/optimized/exports/1.20.4.litematic');
  const original = page.getByRole('link', { name: 'Download original file', exact: true });
  await expect(original).toHaveAttribute('href', '/files/1509/original.schematic');
  const bytes = await (await request.get(optimized.original_url)).body();
  expect(createHash('sha256').update(bytes).digest('hex')).toBe(optimized.original_sha256);

  for (const id of [48, 49, 1343, 1363, 1364, 1365, 1366, 1372]) {
    const machine = catalog.machines.find(machine => machine.id === id)!;
    expect(machine.optimized).toBe(false);
    expect(machine.viewer_url).toBe(`/files/${id}/viewer.litematic`);
    expect(machine.starting_sequence?.length).toBeGreaterThan(0);
    expect(machine.exports.find(entry => entry.mc_version === '1.20.4' && entry.format === 'litematic')?.url)
      .toBe(`/files/${id}/exports/1.20.4.litematic`);
  }
  for (const [id, count] of [[48, 13], [49, 20], [1343, 21]] as const) {
    expect(catalog.machines.find(machine => machine.id === id)?.block_count).toBe(count);
    expect((await request.get(`/files/${id}/optimized/viewer.litematic`)).status()).toBe(404);
  }
  await page.goto('/?id=1363');
  await expect(page.locator('dt:text-is("Blocks") + dd')).toHaveText('550');
  await expect(page.locator('.viewer-caption')).toContainText('Normalized schematic');
  await page.goto('/?id=1372');
  await expect(page.locator('dt:text-is("Blocks") + dd')).toHaveText('275');
  await expect(page.locator('dt:text-is("Direction count") + dd')).toHaveText('3');
  expect((await request.get('/files/1372/optimized/viewer.litematic')).status()).toBe(404);
  await page.goto('/');
  await page.waitForFunction(() => window.fmdbState?.ready);
  const ids = await page.evaluate(() => window.fmdbFilterIds!('{ id: { eq: 1371 }, block_count: { eq: 498 } }'));
  expect(ids).toEqual([1371]);
});

test('machine details exclude piston heads and the No entities category matches empty builds', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const empty = catalog.machines.find(machine => machine.id === 1166)!;
  const withEntities = catalog.machines.find(machine => machine.id === 863)!;
  expect(empty.block_count).toBe(13);
  expect(empty.entity_count).toBe(0);
  expect(withEntities.entity_count).toBe(1);

  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines: [empty, withEntities] } }));
  await page.goto('/?id=1166');
  await expect(page.locator('dt:text-is("Blocks") + dd')).toHaveText('13');
  await expect(page.locator('dt:text-is("Entities") + dd')).toHaveText('0');
  await page.goto(`/?id=${withEntities.id}`);
  await expect(page.locator('dt:text-is("Entities") + dd')).toHaveText('1');

  await page.goto('/');
  await expect(page.locator('.machine-card')).toHaveCount(2);
  const filter = page.getByRole('group', { name: 'Categories' }).getByRole('button', { name: 'No entities', exact: true });
  await filter.click();
  await expect(filter).toHaveAttribute('aria-pressed', 'true');
  await expect(page.locator('.machine-card .card-open')).toHaveAttribute('href', '/?id=1166');
  await filter.click();
  await expect(page.locator('.machine-card')).toHaveCount(2);
});

async function visibleGeometry(page: Page) {
  await expect(page.locator('#schematic-viewer')).toHaveAttribute('data-state', 'ready');
  await expect.poll(() => page.locator('#schematic-viewer canvas').evaluate((canvas: HTMLCanvasElement) => {
    const copy = document.createElement('canvas'); copy.width = canvas.width; copy.height = canvas.height;
    const context = copy.getContext('2d')!; context.drawImage(canvas, 0, 0);
    const pixels = context.getImageData(0, 0, copy.width, copy.height).data;
    let geometry = 0;
    for (let i = 0; i < pixels.length; i += 4) {
      if (pixels[i + 3] > 0 && Math.abs(pixels[i] - pixels[0]) + Math.abs(pixels[i + 1] - pixels[1]) + Math.abs(pixels[i + 2] - pixels[2]) > 80) geometry++;
    }
    return geometry;
  })).toBeGreaterThan(1000);
}

test('catalog, Rust filters, thumbnails, and versioned files load from static hosting', async ({ page, request }) => {
  const response = await request.get('/catalog.json'); expect(response.ok()).toBeTruthy();
  expect(response.headers()['cross-origin-embedder-policy']).toBe('require-corp');
  const { machines } = await response.json(); expect(machines.length).toBeGreaterThanOrEqual(5);
  await page.goto('/'); await page.waitForFunction(() => window.fmdbState?.ready);
  expect(await page.evaluate(() => window.fmdbState!.visibleIds)).toHaveLength(machines.length);
  await expect(page.locator('.machine-card').first()).toBeVisible();
  const ids = await page.evaluate(() => window.fmdbFilterIds!('{ movement_modes: { some: { cycle_gt: { lte: 12 } } } }'));
  expect(ids.length).toBeGreaterThanOrEqual(3);
  const narrowVertical = await page.evaluate(() => window.fmdbFilterIds!(
    '{ id: { eq: 20 }, minimal_push_limit: { eq: 4 }, movement_modes: { some: { pinhole_size: { eq: 2 } } } }'
  ));
  expect(narrowVertical).toEqual([20]);
  for (const machine of machines) {
    expect((await request.get(machine.thumbnail_url)).headers()['content-type']).toBe('image/webp');
    expect((await request.get(machine.original_url)).ok()).toBeTruthy();
    expect((await request.get(machine.viewer_url)).ok()).toBeTruthy();
    for (const capability of machine.exports) expect((await request.get(capability.url)).ok()).toBeTruthy();
  }
  expect((await request.get('/source.zip')).ok()).toBeTruthy();
  await page.goto('/?id=20');
  await expect(page.getByText('Pinhole size · 2 blocks', { exact: true })).toBeVisible();
  await expect(page.locator('dt:has-text("Minimal push limit") + dd')).toHaveText('4');
  await expect(page.locator('dt:has-text("Assumed MCJE version support") + dd')).toHaveText('1.11+');
});

test('catalog scrolling appends batches and restores them when returning from a machine', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machines = Array.from({ length: 55 }, (_, index) => ({
    ...catalog.machines[0], id: index + 1, name: `Machine ${index + 1}`,
    creation_date: 1_600_000_000 + index * 86_400, block_count: 100 - index,
  }));
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/');

  const cards = page.locator('.machine-card h3');
  const names = machines.map(machine => machine.name);
  const latestFirst = names.toReversed();
  await expect(page.locator('#archive-status')).toHaveText('55 machines');
  await expect(cards).toHaveText(latestFirst.slice(0, 24));
  await cards.last().scrollIntoViewIfNeeded();
  await expect(cards).toHaveText(latestFirst.slice(0, 48));
  await cards.last().scrollIntoViewIfNeeded();
  await expect(cards).toHaveText(latestFirst);

  const lastMachine = cards.getByRole('link', { name: 'Machine 1', exact: true });
  await lastMachine.click();
  await expect(page.getByRole('heading', { name: 'Machine 1', level: 1 })).toBeVisible();
  await page.goBack();
  await expect(cards).toHaveText(latestFirst);
  await expect(lastMachine).toBeInViewport();

  const sort = page.getByRole('combobox', { name: 'Sort by' });
  await sort.scrollIntoViewIfNeeded();
  await sort.selectOption('blocks');
  await expect(cards).toHaveText(names.slice(0, 24));
  await cards.last().scrollIntoViewIfNeeded();
  await expect(cards).toHaveText(names.slice(0, 48));

  const input = page.getByRole('textbox', { name: 'Filter the archive' });
  await input.fill('{ unknown_field: { eq: 1 } }');
  await input.press('ControlOrMeta+Enter');
  await expect(page.locator('#filter-error')).toContainText('unknown filter field');
  await expect(cards).toHaveText(names.slice(0, 48));
  await input.fill('{ block_count: { lte: 75 } }');
  await input.press('ControlOrMeta+Enter');
  const matching = names.slice(-30);
  await expect(cards).toHaveText(matching.slice(0, 24));
  await cards.last().scrollIntoViewIfNeeded();
  await expect(cards).toHaveText(matching);
});

test('designer names follow profile priority and detail avatars use custom and default WebPs', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machine = catalog.machines.find(entry => entry.id === 21)!;
  const customAvatar = machine.designers[0].avatar_url!;
  expect(customAvatar).toBeTruthy();
  const names = ['Display name', 'YouTube name', 'Discord name', 'Minecraft name', '@youtube', 'discord.user', 'minecraft-uuid'];
  machine.designers = names.map((_, index): Designer => ({
    id: index,
    display_name: index === 0 ? names[0] : ' ',
    youtube_name: index <= 1 ? names[1] : ' ',
    dc_name: index <= 2 ? names[2] : null,
    mc_name: index <= 3 ? names[3] : null,
    youtube_username: index <= 4 ? names[4] : null,
    dc_username: index <= 5 ? names[5] : null,
    dc_user_id: null,
    mc_uuid: names[6],
    avatar_url: index === 0 ? customAvatar : null,
  }));
  await page.route('**/catalog.json', route => route.fulfill({ json: catalog }));
  await page.goto('/');
  await expect(page.locator('.machine-card', { has: page.locator('h3 a[href="/?id=21"]') }).locator('.card-designer'))
    .toHaveText(names.join(', '));
  await page.goto('/?id=21');
  await expect(page.locator('.designer span')).toHaveText(names);
  const avatars = page.locator('.designer img');
  await expect(avatars.first()).toHaveAttribute('src', customAvatar);
  await expect(avatars.nth(1)).toHaveAttribute('src', /default-avatar.*\.webp$/);
  await expect.poll(() => avatars.evaluateAll(images => images.map(image => (image as HTMLImageElement).naturalWidth)))
    .toEqual(names.map(() => 16));
});

test('designer bubbles rank contributions and open profiles with account links', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const designer = catalog.designers.find(entry => entry.id === 9)!;
  designer.dc_user_id = '123456789012345678';
  catalog.machines.find(machine => machine.id === 48)!.creation_date = null;
  const contributions = catalog.machines
    .filter(machine => machine.designers.some(entry => entry.id === designer.id))
    .sort((a, b) => (b.creation_date ?? -Infinity) - (a.creation_date ?? -Infinity));
  const counts = catalog.designers.map(entry => catalog.machines.filter(machine =>
    machine.designers.some(credit => credit.id === entry.id)).length).filter(Boolean).sort((a, b) => b - a);
  await page.route('**/catalog.json', route => route.fulfill({ json: catalog }));
  await page.goto('/');
  const nav = page.getByRole('navigation', { name: 'Primary navigation' });
  await nav.getByRole('link', { name: 'Designers' }).click();
  await expect(page).toHaveURL('/designers');
  await expect(nav.getByRole('link', { name: 'Designers' })).toHaveAttribute('aria-current', 'page');
  await expect(page.locator('.designer-bubble')).toHaveCount(counts.length);
  const labels = await page.locator('.designer-bubble').evaluateAll(anchors => anchors.map(anchor => anchor.getAttribute('aria-label')));
  expect(labels.map(label => Number(label!.match(/· (\d+) machines?$/)![1]))).toEqual(counts);

  await page.locator(`.designer-bubble[href="/designers?id=${designer.id}"]`).click();
  await expect(page).toHaveURL(`/designers?id=${designer.id}`);
  await page.reload();
  await expect(page.getByRole('heading', { name: designer.youtube_name!, level: 1 })).toBeVisible();
  await expect(page.getByRole('link', { name: 'YouTube', exact: true })).toHaveAttribute('href', `https://www.youtube.com/@${designer.youtube_username}`);
  await expect(page.getByRole('link', { name: 'Discord', exact: true })).toHaveAttribute('href', `https://discord.com/users/${designer.dc_user_id}`);
  await expect(page.getByRole('link', { name: 'NameMC', exact: true })).toHaveAttribute('href', `https://namemc.com/profile/${designer.mc_uuid}`);
  await page.setViewportSize({ width: 320, height: 720 });
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(320);
  await expect(page.locator('.sort-control')).toHaveCount(0);
  const cards = page.locator('.designer-profile .machine-card');
  await expect(cards.locator('h3')).toHaveText(contributions.map(machine => machine.name));
  await cards.first().locator('.card-open').click();
  await expect(page).toHaveURL(`/?id=${contributions[0].id}`);
  await page.locator(`.designer[href="/designers?id=${designer.id}"]`).click();
  await expect(page).toHaveURL(`/designers?id=${designer.id}`);
  await page.goto('/designers?id=999999999');
  await expect(page.getByRole('heading', { name: 'Designer not found' })).toBeVisible();
});

test('live previews use Programmer Art and retain it after reloading', async ({ page }) => {
  await page.goto('/?id=3'); await visibleGeometry(page); await expectProgrammerArtTextures(page);
  await expectVanillaTweaksModels(page);
  await page.reload(); await visibleGeometry(page); await expectProgrammerArtTextures(page);
});

test('filter presets use the normalized block palette', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const palettes = [
    ['sticky_piston', 'glass'],
    ['piston', 'slime_block'],
    ['sticky_piston', 'observer'],
    ['sticky_piston', 'redstone_block'],
    ['sticky_piston', 'redstone_lamp'],
    ['sticky_piston', 'note_block'],
    ['sticky_piston', 'cobblestone'],
    ['sticky_piston', 'slime_block'],
    ['piston', 'glass'],
    ['sticky_piston', 'orange_glazed_terracotta'],
    ['piston', 'honey_block'],
    ['piston', 'sand'],
    ['piston', 'sandstone'],
    ['piston', 'cyan_terracotta'],
    ['piston', 'obsidian'],
    ['piston', 'bedrock'],
    ['glass'],
    ['slime_block'],
    ['honey_block'],
  ];
  const machines = palettes.map((blocks, index) => ({
    ...catalog.machines[0],
    id: index + 1,
    assumed_mcje_version_support: '1.12+',
    block_palette: blocks.map(block => ({ block: `minecraft:${block}`, count: 1 })),
  }));
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/');
  for (const [name, ids] of [
    ['Slimeless', [1, 3, 4, 5, 6, 7, 9, 10, 12, 13, 14, 15, 16, 17]],
    ['Push-only', [2, 9, 11, 12, 13, 14, 15, 16, 17, 18, 19]],
    ['Slimeball-less', [9, 11, 12, 13, 14, 15, 16, 17, 19]],
    ['No redstone blocks', [1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19]],
    ['Sunlight transparent', [1, 2, 8, 9, 11, 17, 18, 19]],
  ] as const) {
    const preset = page.getByRole('button', { name, exact: true });
    await preset.click();
    await expect(page.locator('.machine-card .eyebrow')).toHaveText(ids.map(id => `FM / ${String(id).padStart(4, '0')}`));
    await preset.click();
  }
  await expect(page.getByRole('button', { name: 'Fast engines' })).toHaveCount(0);
});

test('sunlight transparency only includes known version support through 1.12', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const versions = ['Beta 1.7+', '1.5+', '1.8+', '1.11+', '1.12+', '1.13+', '1.15+', null];
  const machines = versions.map((version, index) => ({
    ...catalog.machines[0], id: index + 1, assumed_mcje_version_support: version,
    block_palette: [{ block: 'minecraft:glass', count: 1 }],
  }));
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/');
  await page.getByRole('button', { name: 'Sunlight transparent', exact: true }).click();
  await expect(page.locator('.machine-card .eyebrow')).toHaveText([1, 2, 3, 4, 5].map(id => `FM / 000${id}`));
});

test('the Fast category matches machines with any mode at or above 3.333 blocks per second', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const mode = (x: number, y: number, z: number, cycle_gt: number | string) => ({ x, y, z, cycle_gt, transformation_mask: 1 });
  const fixtures = [
    [mode(3333, 0, 0, 20000)],
    [mode(3333, 0, 0, 20001)],
    [mode(1, 0, 0, 10), mode(0, -1, 1, 12)],
    [mode(1, 0, 0, '4294967296')],
    [],
  ];
  const machines = fixtures.map((movement_modes, index) => ({
    ...catalog.machines[0], id: index + 1, creation_date: null, movement_modes,
  }));
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/');
  const fast = page.getByRole('group', { name: 'Categories' }).getByRole('button', { name: 'Fast', exact: true });
  await fast.click();
  await expect.poll(() => page.evaluate(() => window.fmdbState?.visibleIds)).toEqual([1, 3]);
  await page.reload();
  await expect(fast).toHaveAttribute('aria-pressed', 'true');
  await expect.poll(() => page.evaluate(() => window.fmdbState?.visibleIds)).toEqual([1, 3]);
});

test('directionality presets use direction counts even when movement mode counts differ', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machines = [1, 2, 3, 4, 5, 6, 0].map((directions, index) => ({
    ...catalog.machines[0], id: index + 1, direction_count: directions, movement_mode_count: directions + 1,
  }));
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/');
  const presets = page.getByRole('group', { name: 'Directionality' });
  const matches = [
    ['Unidirectional', [1]], ['Bidirectional', [2]], ['Tridirectional', [3]],
    ['Quadridirectional', [4]], ['Multidirectional (5+)', [5, 6]],
  ] as const;
  await expect(presets.getByRole('button')).toHaveText(matches.map(([name]) => name));
  for (const [name, ids] of matches) {
    await presets.getByRole('button', { name, exact: true }).click();
    await expect(presets.getByRole('button', { pressed: true })).toHaveText(name);
    await expect(page.locator('.machine-card .eyebrow')).toHaveText(ids.map(id => `FM / 000${id}`));
  }
  await expect(page.getByRole('textbox', { name: 'Filter the archive' })).toHaveValue('{ direction_count: { gte: 5 } }');
});

test('movement alignment presets match the number and magnitudes of non-zero components of individual modes', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const mode = (x: number, y: number, z: number) => ({ x, y, z, cycle_gt: 20, transformation_mask: 1 });
  const fixtures = [
    [mode(3, 0, 0)], [mode(0, -3, 0)], [mode(0, 0, 3)],
    [mode(3, -3, 0)], [mode(3, 0, 3)], [mode(0, -3, -3)],
    [mode(3, -2, 0)], [mode(3, 0, 2)], [mode(0, -3, 2)],
    [mode(-3, 3, -3)], [mode(3, 1, 2)], [mode(3, -3, 2)],
    [mode(1, 0, 0), mode(0, 1, 2)], [mode(2, 2, 0), mode(2, 2, -2)], [mode(0, 0, 0)], [],
  ];
  const machines = fixtures.map((movement_modes, index) => ({
    ...catalog.machines[0], id: index + 1, creation_date: null, movement_modes,
    direction_count: movement_modes.length, movement_mode_count: movement_modes.length,
  }));
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/');
  const presets = page.getByRole('group', { name: 'Movement alignment' });
  const matches = [
    ['Axial', [1, 2, 3, 13]], ['Planar diagonal', [4, 5, 6, 14]], ['Planar oblique', [7, 8, 9, 13]],
    ['Spatial diagonal', [10, 14]], ['Spatial oblique', [11, 12]],
  ] as const;
  await expect(presets.getByRole('button')).toHaveText(matches.map(([name]) => name));
  for (const [name, ids] of matches) {
    await presets.getByRole('button', { name, exact: true }).click();
    await expect(presets.getByRole('button', { pressed: true })).toHaveText(name);
    await expect.poll(() => page.evaluate(() => window.fmdbState?.visibleIds)).toEqual(ids);
  }

  await page.getByRole('button', { name: 'Bidirectional', exact: true }).click();
  await presets.getByRole('button', { name: 'Planar diagonal', exact: true }).click();
  await page.reload();
  await expect(presets.getByRole('button', { pressed: true })).toHaveText('Planar diagonal');
  await expect.poll(() => page.evaluate(() => window.fmdbState?.visibleIds)).toEqual([14]);
});

test('the directionality mismatch preset finds different counts and the details show known values', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const bidirectional = catalog.machines.find(machine => machine.id === 3)!;
  const vertical = catalog.machines.find(machine => machine.id === 20)!;
  const mode = vertical.movement_modes[0];
  const twoModes = {
    ...vertical,
    build_cost: 3055 / 6,
    direction_count: 1,
    movement_mode_count: 2,
    movement_modes: [mode, { ...mode, cycle_gt: Number(mode.cycle_gt) + 2 }],
    creation_date: null,
    source_data_version: null,
    assumed_mcje_version_support: null,
    minimal_push_limit: null,
    designers: [],
  };
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines: [bidirectional, twoModes] } }));

  await page.goto('/');
  await expect(page.locator('.machine-card')).toHaveCount(2);
  const preset = page.getByRole('button', { name: 'Directonality ≠ movement modes', exact: true });
  await preset.click();
  await page.reload();
  await expect(preset).toHaveAttribute('aria-pressed', 'true');
  await expect(page.locator('.machine-card .card-open')).toHaveAttribute('href', '/?id=20');
  await page.locator('.machine-card .card-open').click();

  const stats = page.locator('.statistics .stats');
  await expect(stats.locator('dt')).toHaveText(['Blocks', 'Entities', 'Build cost', 'Dimensions', 'Direction count', 'Movement mode count']);
  await expect(stats.locator('dt:has-text("Build cost") + dd')).toHaveText('509.17 points');
  await expect(stats.locator('dt:has-text("Direction count") + dd')).toHaveText('1');
  await expect(stats.locator('dt:has-text("Movement mode count") + dd')).toHaveText('2');
  await expect(page.locator('.statistics').getByRole('heading', { name: 'Designers' })).toHaveCount(0);

  const verification = page.locator('.statistics details.verification');
  await expect(verification).not.toHaveAttribute('open', '');
  await expect(verification.locator('.engine-check').first()).toBeHidden();
  await verification.locator('summary').click();
  await expect(verification.locator('.engine-check').first()).toBeVisible();
  const checks = verification.locator('.engine-check');
  await expect(page.locator('.statistics .stat-check-title')).toHaveText(catalog.stats.map(stat => stat.label));
  await expect(checks).toHaveCount(catalog.stats.reduce((count, stat) => count + stat.engines.length, 0));
  let index = 0;
  for (const stat of catalog.stats) {
    for (const engine of stat.engines) {
      const result = vertical.engine_results[engine];
      const skipped = result?.errors.some(error => error.startsWith('Skipped:'));
      const verified = vertical.verified[stat.id].includes(engine);
      const expectedClass = skipped || (!verified && !result) ? /muted/ : verified ? /verified/ : /failed/;
      await expect(checks.nth(index)).toContainText(engine);
      await expect(checks.nth(index)).toHaveClass(expectedClass);
      index++;
    }
  }
});

test('verification distinguishes skipped engines from failed checks', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machine = catalog.machines.find(machine => machine.id === 1509)!;
  const legacy = catalog.models.filter(model => model.game_version === '1.12.2').map(model => model.label);
  expect(legacy).toHaveLength(2);
  for (const engine of legacy) {
    machine.engine_results[engine] = { modes: [], errors: ['Skipped: assumed MCJE version is newer than 1.12'] };
    for (const stat of catalog.stats) machine.verified[stat.id] = machine.verified[stat.id].filter(label => label !== engine);
  }
  await page.route('**/catalog.json', route => route.fulfill({ json: catalog }));
  await page.goto(`/?id=${machine.id}`);
  const verification = page.locator('.statistics details.verification');
  await verification.locator('summary').click();
  await expect(verification.locator('.engine-state', { hasText: /^Skipped$/ })).toHaveCount(6);
  await expect(verification.locator('.engine-check.muted')).toHaveCount(6);
  await page.goto('/?page=engines');
  const row = page.locator('.model-results tbody tr').filter({ has: page.getByRole('link', { name: String(machine.id), exact: true }) });
  await expect(row.getByText('Skipped', { exact: true })).toHaveCount(6);
});

test('assumed MCJE version presets include labels up to the selected version', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const versions: AssumedMcjeVersionSupport[] = ['Beta 1.7+', '1.5+', '1.8+', '1.11+', '1.12+', '1.13+', '1.15+'];
  const machines = versions.map((version, i) => ({
    ...catalog.machines[0],
    id: i + 1,
    assumed_mcje_version_support: version,
  }));
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/');
  const presets = page.getByRole('group', { name: 'MCJE version' });
  await expect(presets.getByRole('button')).toHaveText(versions);
  for (const [i, version] of versions.entries()) {
    await presets.getByRole('button', { name: version, exact: true }).click();
    await expect(presets.getByRole('button', { pressed: true })).toHaveText(version);
    await expect(page.locator('.machine-card .eyebrow')).toHaveText(
      machines.slice(0, i + 1).map(machine => `FM / 000${machine.id}`),
    );
  }
});

test('presets stack in the editable GraphQL filter', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const fixtures = [
    ['1.12+', 1, 'piston', 6, 3],
    ['1.15+', 1, 'piston', 6, 3],
    ['1.12+', 2, 'piston', 6, 3],
    ['1.12+', 1, 'slime_block', 6, 2],
    ['1.12+', 1, 'sticky_piston', 6, 3],
    ['1.12+', 1, 'piston', 8, 3],
    ['1.12+', 1, 'piston', 6, 4],
    ['1.12+', 1, 'piston', 6, null],
  ] as const;
  const machines = fixtures.map(([version, directions, block, count, pushLimit], index) => ({
    ...catalog.machines[0], id: index + 1, creation_date: null, block_count: count,
    assumed_mcje_version_support: version, direction_count: directions, movement_mode_count: directions,
    block_palette: [{ block: `minecraft:${block}`, count }], minimal_push_limit: pushLimit,
  }));
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/');
  const panel = page.getByRole('region', { name: 'Filter the archive' });
  const groups = panel.locator('.filter-presets').getByRole('group');
  await expect(groups).toHaveCount(4);
  for (const [index, name] of ['MCJE version', 'Directionality', 'Movement alignment', 'Categories'].entries()) {
    await expect(groups.nth(index)).toHaveAccessibleName(name);
  }
  const input = panel.getByRole('textbox', { name: 'Filter the archive' });
  const cards = page.locator('.machine-card .eyebrow');
  const expectOrder = (ids: number[]) => expect(cards).toHaveText(ids.map(id => `FM / 000${id}`));
  const query = '{ block_count: { lte: 7 } }';
  await input.fill(query);
  await panel.getByRole('button', { name: 'Apply filter' }).click();
  await panel.getByRole('button', { name: '1.12+', exact: true }).click();
  await panel.getByRole('button', { name: 'Unidirectional', exact: true }).click();
  await panel.getByRole('group', { name: 'Categories' })
    .getByRole('button', { name: 'Minimal push limit ≤ 3', exact: true }).click();
  await panel.getByRole('button', { name: 'Slimeless', exact: true }).click();
  await panel.getByRole('button', { name: 'Push-only', exact: true }).click();
  const combined = await input.inputValue();
  for (const clause of [query, 'assumed_mcje_version_support', 'direction_count: { eq: 1 }', 'minimal_push_limit: { lte: 3 }', 'minecraft:slime_block', 'minecraft:sticky_piston']) {
    expect(combined).toContain(clause);
  }
  expect(await page.evaluate(query => window.fmdbFilterIds!(query), combined)).toEqual([1]);
  await expectOrder([1]);

  await panel.getByRole('button', { name: 'Slimeless', exact: true }).click();
  const remaining = await input.inputValue();
  expect(remaining).not.toContain('minecraft:slime_block');
  await expectOrder([1, 4]);
  const edited = remaining.replace('lte: 7', 'lte: 8');
  await input.fill(edited);
  await input.press('ControlOrMeta+Enter');
  await expectOrder([1, 4, 6]);
  await page.getByRole('link', { name: 'Timeline', exact: true }).click();
  await page.goBack();
  await expect(panel.getByRole('button', { pressed: true })).toHaveText(['1.12+', 'Unidirectional', 'Push-only', 'Minimal push limit ≤ 3']);
  await expect(input).toHaveValue(edited);
  await expectOrder([1, 4, 6]);

  const manual = edited.replace('direction_count: { eq: 1 }', 'direction_count: { eq: 2 }');
  await input.fill(manual);
  await input.press('ControlOrMeta+Enter');
  await expect(panel.getByRole('button', { pressed: true })).toHaveCount(0);
  await expect(input).toHaveValue(manual);
  await expectOrder([3]);

  await panel.getByRole('button', { name: 'Reset', exact: true }).click();
  await expect(panel.getByRole('button', { pressed: true })).toHaveCount(0);
  await expect(input).toHaveValue('{}');
  await expectOrder([1, 2, 3, 4, 5, 6, 7, 8]);
});

test('speed sorting distinguishes long cycles one tick apart', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machine = catalog.machines[0];
  const mode = { x: 0, y: 0, z: 328, transformation_mask: 1 };
  const cycle = 10n ** 139n;
  const machines = [
    { ...machine, id: 1, movement_modes: [{ ...mode, cycle_gt: String(cycle + 1n) }] },
    { ...machine, id: 2, movement_modes: [{ ...mode, cycle_gt: String(cycle) }] },
    { ...machine, id: 3, movement_modes: [{ ...mode, cycle_gt: 20 }] },
  ];
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/');
  const sort = page.getByRole('combobox', { name: 'Sort by' });
  const cards = page.locator('.machine-card .eyebrow');
  await sort.selectOption('speed');
  await expect(cards).toHaveText(['FM / 0003', 'FM / 0002', 'FM / 0001']);
  await page.getByRole('button', { name: 'Sort ascending' }).press('Space');
  await expect(cards).toHaveText(['FM / 0001', 'FM / 0002', 'FM / 0003']);
});

test('catalog sorts each metric in both directions and keeps missing values last', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machine = catalog.machines[0];
  const mode = (x: number, cycle_gt: number, pinhole_size?: number | null) =>
    ({ x, y: 0, z: 0, cycle_gt, pinhole_size, transformation_mask: 1 });
  const machines = [
    { ...machine, id: 1, creation_date: null, block_count: 9, build_cost: null, size_x: 3, size_y: 3, size_z: 3,
      movement_modes: [], direction_count: 0, movement_mode_count: 0, minimal_push_limit: null },
    { ...machine, id: 2, creation_date: 0, block_count: 6, build_cost: 4.6662, size_x: 8, size_y: 8, size_z: 8,
      movement_modes: [mode(1, 20, 8), mode(2, 10, 2), mode(1, 18)], direction_count: 1, movement_mode_count: 3, minimal_push_limit: 6 },
    { ...machine, id: 3, creation_date: 100, block_count: 7, build_cost: 4.6661, size_x: 7, size_y: 1, size_z: 1,
      movement_modes: [mode(3, 20, 5), mode(-1, 20, null)], direction_count: 2, movement_mode_count: 2, minimal_push_limit: 2 },
    { ...machine, id: 4, creation_date: null, block_count: 6, build_cost: 1.5, size_x: 6, size_y: 1, size_z: 1,
      movement_modes: [mode(1, 20)], direction_count: 1, movement_mode_count: undefined, minimal_push_limit: 3 },
  ];
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/');
  const sort = page.getByRole('combobox', { name: 'Sort by' });
  const direction = page.getByRole('button', { name: 'Sort ascending' });
  const cards = page.locator('.machine-card .eyebrow');
  const expectOrder = (ids: number[]) => expect(cards).toHaveText(ids.map(id => `FM / 000${id}`));
  await expect(sort.locator('option')).toHaveText([
    'Creation date', 'Archive order', 'Block count', 'Build cost', 'Speed (blocks/s)', 'Minimal push limit',
    'Volume', 'Pinhole size', 'Direction count', 'Movement mode count',
  ]);
  await expect(sort).toHaveValue('date');
  await expect(direction).toHaveAttribute('aria-pressed', 'false');
  await expect(direction).toHaveText('↓');
  await expectOrder([3, 2, 1, 4]);

  const orders: [string, number[], number[]][] = [
    ['date', [2, 3, 1, 4], [3, 2, 1, 4]],
    ['id', [1, 2, 3, 4], [4, 3, 2, 1]],
    ['blocks', [2, 4, 3, 1], [1, 3, 2, 4]],
    ['build_cost', [4, 3, 2, 1], [2, 3, 4, 1]],
    ['speed', [4, 3, 2, 1], [2, 3, 4, 1]],
    ['push', [3, 4, 2, 1], [2, 4, 3, 1]],
    ['volume', [4, 3, 1, 2], [2, 1, 3, 4]],
    ['pinhole', [2, 3, 1, 4], [3, 2, 1, 4]],
    ['directions', [1, 2, 4, 3], [3, 2, 4, 1]],
    ['modes', [1, 4, 3, 2], [2, 3, 4, 1]],
  ];
  for (const [option, lowToHigh, highToLow] of orders) {
    await sort.selectOption(option);
    await direction.click();
    await expectOrder(lowToHigh);
    await direction.click();
    await expectOrder(highToLow);
  }

  await direction.click();
  await sort.selectOption('speed');
  await expect(direction).toHaveAttribute('aria-pressed', 'true');
  await expect(direction).toHaveText('↑');
  await expectOrder([4, 3, 2, 1]);
  await page.getByRole('textbox', { name: 'Filter the archive' }).fill('{ block_count: { lte: 7 } }');
  await page.getByRole('button', { name: 'Apply filter' }).click();
  await expectOrder([4, 3, 2]);
  await direction.click();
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

test('header navigation opens each page, preserves filters, and supports history', async ({ page }) => {
  await page.goto('/'); await page.waitForFunction(() => window.fmdbState?.ready);
  const navigation = page.getByRole('navigation', { name: 'Primary navigation' });
  await page.locator('#filter-input').fill('{ block_count: { lte: 7 } }');
  await page.getByRole('button', { name: 'Apply filter', exact: true }).click();
  for (const name of ['Designers', 'Timeline', 'Pareto frontier', 'Open problems', 'About', 'Simulator engines']) {
    await navigation.getByRole('link', { name, exact: true }).click();
    await expect(page.getByRole('heading', { name, level: 1 })).toBeVisible();
    await expect(navigation.getByRole('link', { name, exact: true })).toHaveAttribute('aria-current', 'page');
    await expect(page.locator('#schematic-viewer, #filter-input')).toHaveCount(0);
  }
  await page.goBack(); await expect(page.getByRole('heading', { name: 'About', level: 1 })).toBeVisible();
  await page.goBack(); await expect(page.getByRole('heading', { name: 'Open problems', level: 1 })).toBeVisible();
  await navigation.getByRole('link', { name: 'Catalog', exact: true }).click();
  await expect(page.locator('#filter-input')).toHaveValue('{ block_count: { lte: 7 } }');
  await expect(navigation.getByRole('link', { name: 'Catalog', exact: true })).toHaveAttribute('aria-current', 'page');
  await page.setViewportSize({ width: 390, height: 844 });
  for (const name of ['Catalog', 'Designers', 'Timeline', 'Pareto frontier', 'Open problems', 'About', 'Simulator engines']) await expect(navigation.getByRole('link', { name, exact: true })).toBeVisible();
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(390);
  await page.goto('/?page=about');
  await expect(page).toHaveTitle('About | Flying Machine DB');
  await expect(page.getByRole('heading', { name: 'About', level: 1 })).toBeVisible();
  await expect(page.getByRole('heading', { name: 'Catalog for Minecraft Java Edition engines', level: 3 })).toBeVisible();
  await expect(page.getByRole('link', { name: 'contribution guide' })).toHaveAttribute('href', 'https://github.com/KK-mp4/fmdb/blob/main/CONTRIBUTING.md');
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(390);
});

test('saved catalog filters and sorting persist and the filter is shared by Timeline and Pareto', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const fixtures = [
    [101, 'Slow compact', 4, 20, 300, 1],
    [102, 'Fast larger', 7, 10, 100, 1],
    [103, 'Fast compact', 3, 5, 200, 2],
    [104, 'Large machine', 12, 20, 400, 1],
  ] as const;
  const machines = fixtures.map(([id, name, block_count, cycle_gt, creation_date, direction_count]) => ({
    ...catalog.machines[0], id, name, block_count, creation_date, direction_count, movement_mode_count: direction_count,
    movement_modes: [1, -1].slice(0, direction_count).map(x => ({ x, y: 0, z: 0, cycle_gt, transformation_mask: 1 })),
  }));
  const timeline_events = [{ title: 'Archive milestone', occurred_at: 200, date_precision: 'day' }];
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines, timeline_events } }));
  await page.goto('/');

  const input = page.getByRole('textbox', { name: 'Filter the archive' });
  const apply = page.getByRole('button', { name: 'Apply filter', exact: true });
  const sort = page.getByRole('combobox', { name: 'Sort by' });
  const ascending = page.getByRole('button', { name: 'Sort ascending' });
  const preset = page.getByRole('button', { name: 'Unidirectional', exact: true });
  const catalogTitles = page.locator('.machine-card h3');
  await input.fill('{ block_count: { lte: 7 } }');
  await preset.click();
  const saved = await input.inputValue();
  await input.fill('{ unknown_field: { eq: 1 } }');
  await apply.click();
  await expect(page.locator('#filter-error')).toContainText('unknown filter field');
  await sort.selectOption('blocks');
  await ascending.click();
  await expect(catalogTitles).toHaveText(['Slow compact', 'Fast larger']);

  const editFilter = page.getByRole('link', { name: 'Edit active catalog filter' });
  const timelineTitles = page.locator('.timeline-machine h3');
  await page.getByRole('link', { name: 'Timeline', exact: true }).click();
  await expect(timelineTitles).toHaveText(['Fast larger', 'Slow compact']);
  await page.reload();
  await expect(timelineTitles).toHaveText(['Fast larger', 'Slow compact']);
  await expect(page.locator('.timeline-milestone h3')).toHaveText('Archive milestone');
  await expect(editFilter).toBeVisible();

  await page.goto('/?page=pareto');
  await expect(page.locator('#pareto-count')).toHaveText('2 plotted · 2 on the frontier');
  await editFilter.click();
  await expect(input).toHaveValue(saved);
  await expect(preset).toHaveAttribute('aria-pressed', 'true');
  await expect(sort).toHaveValue('blocks');
  await expect(ascending).toHaveAttribute('aria-pressed', 'true');
  await expect(catalogTitles).toHaveText(['Slow compact', 'Fast larger']);

  await preset.click();
  await expect(input).toHaveValue('{ block_count: { lte: 7 } }');
  await expect(catalogTitles).toHaveText(['Fast compact', 'Slow compact', 'Fast larger']);
  await page.getByRole('button', { name: 'Reset', exact: true }).click();
  await page.goto('/?page=pareto');
  await expect(page.locator('#pareto-count')).toHaveText('4 plotted · 1 on the frontier');
  await expect(editFilter).toHaveCount(0);
});

test('open problem pages render Markdown and local images after direct navigation', async ({ page }) => {
  const title = 'Establishing a lower bound on the slimeball cost of unidirectional horizontal flying machines';
  const path = '/open-problems/3';
  await page.goto('/open-problems');
  await page.locator(`.problem-list-link[href="${path}"]`).click();
  await expect(page).toHaveURL(path);

  const article = page.getByRole('article');
  await expect(article.getByRole('heading', { name: title, level: 1 })).toBeVisible();
  await expect(article.getByRole('heading', { name: 'Goal', level: 2 })).toBeVisible();
  await expect(article.getByRole('heading', { name: 'Known upper bound', level: 2 })).toBeVisible();
  await expect(article.getByRole('link', { name: 'FM-452' })).toHaveAttribute('href', '/?id=452');
  await expect(article.getByRole('link', { name: 'FM-1987' })).toHaveAttribute('href', '/?id=1987');
  await expect(page.locator('.problem-detail > .problem-meta')).toContainText('Problem #3');
  await expect(page.locator('.problem-detail > .problem-meta')).toContainText('Difficulty 80/100');
  await page.reload();
  await expect(page).toHaveTitle(`${title} | Flying Machine DB`);
  const images = article.getByRole('img');
  await expect(images).toHaveCount(3);
  await expect(images.last()).toHaveAccessibleName(/18 gt\/cycle/);
  await expect.poll(() => images.evaluateAll(elements =>
    elements.every(element => (element as HTMLImageElement).naturalWidth > 0))).toBe(true);

  await page.getByRole('link', { name: '← Open problems' }).click();
  await expect(page).toHaveURL('/open-problems');
  await page.goto('/open-problems/missing-problem');
  await expect(page.getByRole('heading', { name: 'Problem not found' })).toBeVisible();
});

test('open problem cards show stored status, difficulty, and Goal previews in numeric order', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  expect(catalog.open_problems?.map(problem => [problem.id, problem.solved, problem.difficulty])).toEqual([
    [1, false, 100], [2, true, 100], [3, false, 80], [4, false, 60],
    [5, false, 70], [6, false, 15], [7, false, 90], [8, false, 100],
    [9, false, 80], [10, true, 30], [11, false, 70], [12, false, 100],
    [13, false, 70], [14, true, 70], [15, false, 100], [16, false, 90],
    [17, false, 70], [18, false, 80], [19, false, 65], [20, false, 90],
    [21, false, 100], [22, true, 90],
  ]);
  await page.goto('/open-problems');
  const cards = page.locator('.problem-list-link');
  await expect(page.locator('.problem-heading p')).toHaveText('18 open · 4 closed');
  await expect(cards).toHaveCount(22);
  await expect(cards.locator('.eyebrow')).toHaveText(Array.from({ length: 22 }, (_, index) => `#${index + 1}`));
  await expect(cards.locator('.problem-status.solved')).toHaveCount(4);
  await expect(cards.nth(1).locator('.problem-status')).toHaveText('Solved');
  await expect(cards.nth(9).locator('.problem-status')).toHaveText('Solved');
  await expect(cards.last().locator('.problem-status')).toHaveText('Solved');
  await expect(cards.nth(2).locator('.problem-goal')).toContainText('Construct a unidirectional horizontal flying machine with a slimeball cost of at most 4');
  await expect(cards.nth(2).locator('.problem-goal')).toContainText('no honey blocks');
  await expect(cards.first().locator('.problem-goal')).toContainText('Improve the upper bound on flying machine speed.');
  await expect(cards.nth(5).getByRole('meter', { name: 'Difficulty' })).toHaveAttribute('value', '15');
  await page.setViewportSize({ width: 390, height: 844 });
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(390);

  await page.locator('.problem-list-link[href="/open-problems/12"]').click();
  await expect(page).toHaveURL('/open-problems/12');
  await expect(page.getByRole('heading', { name: 'The function', exact: true })).toBeVisible();
  await expect(page.locator('.problem-detail > .problem-meta')).toContainText('Difficulty 100/100');
  const attachment = page.getByRole('link', { name: '4 × 4 × 4 challenge spreadsheet' });
  const attachmentUrl = await attachment.getAttribute('href');
  expect(attachmentUrl).toMatch(/^\/assets\/1-.*\.xlsx$/);
  const spreadsheet = await request.get(attachmentUrl!);
  expect(spreadsheet.ok()).toBe(true);
  expect((await spreadsheet.body()).subarray(0, 2).toString()).toBe('PK');

  await page.goto('/open-problems/10');
  await expect(page.locator('.problem-detail .problem-status')).toHaveText('Solved');
  await expect(page.getByRole('link', { name: 'FM-1967' })).toHaveAttribute('href', '/?id=1967');
  await expect(page.getByRole('link', { name: 'FM-2006' })).toHaveAttribute('href', '/?id=2006');
  const schematic = page.getByRole('link', { name: 'original schematic' });
  const original = await request.get((await schematic.getAttribute('href'))!);
  expect(createHash('sha256').update(await original.body()).digest('hex'))
    .toBe(catalog.machines.find(machine => machine.id === 1967)!.original_sha256);

  await page.goto('/open-problems/22');
  await expect(page.locator('.problem-detail .problem-status')).toHaveText('Solved');
  await expect(page.getByRole('link', { name: 'FM-2036', exact: true })).toHaveAttribute('href', '/?id=2036');
  await expect(page.getByRole('link', { name: 'Download the original FM-2036 schematic' }))
    .toHaveAttribute('href', '/files/2036/original.schematic');
});

test('agent prompt copies the site join instructions and handles clipboard failure', async ({ page, context, request }) => {
  const response = await request.get('/join.txt');
  expect(response.ok()).toBe(true);
  expect(response.headers()['content-type']).toContain('text/plain');
  const instructions = await response.text();
  expect(instructions).toContain('/web/open-problems/N/README.md');
  expect(instructions).toContain('https://github.com/Dryhb/Lean-MineCraft-Model/pulls');
  expect(instructions).toContain('https://github.com/KK-mp4/fmdb/pulls');

  await context.grantPermissions(['clipboard-read', 'clipboard-write']);
  await page.goto('/open-problems');
  const prompt = `Read ${new URL('/join.txt', page.url()).href} and follow it.`;
  const join = page.getByRole('region', { name: 'Connect your agent' });
  await join.getByRole('button', { name: 'Copy prompt' }).click();
  await expect(join.getByRole('status')).toHaveText('Prompt copied to clipboard.');
  expect(await page.evaluate(() => navigator.clipboard.readText())).toBe(prompt);
  await expect(join.getByRole('link', { name: 'Read the full instructions' })).toHaveAttribute('href', '/join.txt');

  await page.reload();
  await page.evaluate(() => Object.defineProperty(navigator.clipboard, 'writeText', {
    value: () => Promise.reject(new Error('Clipboard unavailable')),
  }));
  await join.getByRole('button', { name: 'Copy prompt' }).click();
  await expect(join.getByRole('status')).toContainText('Could not copy automatically');
  expect(await page.evaluate(() => window.getSelection()?.toString())).toBe(prompt);
});

test('Pareto frontier compares machine metrics, groups ties, and supports zoom and pan', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machine = catalog.machines[0];
  const mode = (cycle_gt: number, pinhole_size: number | null) =>
    ({ x: 1, y: 0, z: 0, cycle_gt, pinhole_size, transformation_mask: 1 });
  const machines = [
    { ...machine, id: 101, name: 'Fast', block_count: 9, size_x: 8, size_y: 2, size_z: 1, movement_modes: [mode(5, 7), mode(20, 2)], minimal_push_limit: 4 },
    { ...machine, id: 102, name: 'Compact', block_count: 5, size_x: 5, size_y: 2, size_z: 1, movement_modes: [mode(10, 3)], minimal_push_limit: 2 },
    { ...machine, id: 103, name: 'Compact twin', block_count: 5, size_x: 5, size_y: 2, size_z: 1, movement_modes: [mode(10, 5)], minimal_push_limit: 2 },
    { ...machine, id: 104, name: 'Slower', block_count: 5, size_x: 6, size_y: 1, size_z: 1, movement_modes: [mode(20, null)], minimal_push_limit: null },
    { ...machine, id: 105, name: 'Bulkier', block_count: 11, size_x: 8, size_y: 2, size_z: 1, movement_modes: [mode(5, 2)], minimal_push_limit: 5 },
    { ...machine, id: 106, name: 'No movement', block_count: 4, size_x: 4, size_y: 1, size_z: 1, movement_modes: [], minimal_push_limit: null },
  ];
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/?page=pareto');
  await expect(page).toHaveTitle('Pareto frontier | Flying Machine DB');
  const x = page.getByLabel('Horizontal axis');
  const y = page.getByLabel('Vertical axis');
  const count = page.locator('#pareto-count');
  const stage = page.locator('.pareto-stage');
  const scatterplot = page.getByRole('group', { name: 'Machine scatterplot' });
  const tie = scatterplot.getByRole('button', { name: /^Compact, Compact twin ·/ });
  await expect(x).toHaveValue('speed');
  await expect(y).toHaveValue('blocks');
  const desktopChart = (await stage.boundingBox())!;
  const desktopControls = (await y.boundingBox())!;
  expect(desktopChart.x).toBeGreaterThan(desktopControls.x + desktopControls.width);
  expect(desktopChart.y + desktopChart.height).toBeCloseTo(page.viewportSize()!.height, 0);
  const footer = (await page.locator('.site-footer').boundingBox())!;
  expect(footer.x + footer.width).toBeLessThanOrEqual(desktopChart.x);
  await expect(count).toHaveText('5 plotted · 3 on the frontier · 1 missing data');
  await expect(tie).toHaveText('2');
  await expect(scatterplot.getByRole('button', { name: /^Slower ·/ })).not.toHaveAccessibleName(/On the frontier/);
  await expect(scatterplot.getByRole('button', { name: /^Bulkier ·/ })).not.toHaveAccessibleName(/On the frontier/);
  await expect(scatterplot.getByRole('button', { name: /^Fast ·/ })).toHaveAccessibleName(/Speed \(blocks\/s\) 4.*On the frontier/);

  await tie.hover();
  await expect(page.locator('#pareto-preview')).toContainText('2 machines at this point');
  await expect(page.locator('#pareto-preview .machine-card h3')).toHaveText(['Compact', 'Compact twin']);
  await expect(page.locator('#pareto-preview img')).toHaveCount(2);
  await tie.click();
  await expect(page.locator('#pareto-preview')).toBeHidden();
  await expect(page.getByRole('link', { name: 'Compact', exact: true })).toHaveAttribute('href', '/?id=102');
  await expect(page.getByRole('link', { name: 'Compact twin', exact: true })).toHaveAttribute('href', '/?id=103');

  const box = (await scatterplot.boundingBox())!;
  const transform = () => tie.evaluate(button => button.style.transform);
  const reset = page.getByRole('button', { name: 'Reset view' });
  const original = await transform();
  await page.mouse.move(box.x + box.width / 2, box.y + box.height * 0.87);
  await page.mouse.wheel(0, -200);
  await expect(reset).toBeEnabled();
  await expect.poll(transform).not.toBe(original);
  const zoomed = await transform();
  await page.mouse.down();
  await page.mouse.move(box.x + box.width / 2 + 50, box.y + box.height * 0.87 - 25, { steps: 4 });
  await page.mouse.up();
  await expect.poll(transform).not.toBe(zoomed);
  await reset.click();
  await expect.poll(transform).toBe(original);
  await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2);
  await page.mouse.wheel(0, 500);
  await page.evaluate(() => new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve))));
  expect(await page.evaluate(() => window.scrollY)).toBe(0);

  await y.selectOption('speed');
  await expect(x).toHaveValue('blocks');
  await expect(count).toHaveText('5 plotted · 3 on the frontier · 1 missing data');
  await x.selectOption('volume');
  await expect(count).toHaveText('5 plotted · 5 on the frontier · 1 missing data');
  await x.selectOption('push');
  await y.selectOption('pinhole');
  await expect(count).toHaveText('4 plotted · 2 on the frontier · 2 missing data');
  await expect(scatterplot.getByRole('button', { name: /^Fast ·/ })).toHaveAccessibleName(/Minimal push limit 4.*Pinhole size 2.*On the frontier/);
  await page.setViewportSize({ width: 390, height: 844 });
  const mobileChart = (await stage.boundingBox())!;
  const mobileControls = (await y.boundingBox())!;
  expect(mobileChart.y).toBeGreaterThan(mobileControls.y + mobileControls.height);
  expect(mobileChart.width).toBe(390);
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(390);
});

test('Pareto previews limit large ties and let users browse all machines after selection', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machines = Array.from({ length: 13 }, (_, i) => ({ ...catalog.machines[0], id: i + 1, name: `Machine ${i + 1}` }));
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/?page=pareto');
  const point = page.locator('.pareto-point');
  const preview = page.locator('#pareto-preview');
  const selection = page.locator('#pareto-selection');
  await point.hover();
  await expect(preview.locator('.machine-card')).toHaveCount(3);
  await expect(preview).toContainText('+10 more');
  await page.mouse.move(0, 0);
  await expect(preview).toBeHidden();
  await point.focus();
  await expect(preview).toBeVisible();
  await point.press('Enter');
  await expect(selection.locator('.machine-card')).toHaveCount(6);
  await expect(page.getByLabel('Horizontal axis')).toBeInViewport();
  const more = selection.getByRole('button', { name: /Show more/ });
  await more.click();
  await more.click();
  await expect(more).toBeHidden();
  await expect(selection.locator('h3')).toHaveText(machines.map(machine => machine.name));
  await page.getByLabel('Horizontal axis').selectOption('volume');
  await expect(selection).toBeHidden();
});

test('Pareto frontier applies the cycle limit on all axes', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machine = catalog.machines[0];
  const mode = (cycle_gt: number | string, x = 1) => ({ x, y: 0, z: 0, cycle_gt, transformation_mask: 1 });
  const machines = [
    { ...machine, id: 101, name: 'At the limit', block_count: 8, movement_modes: [mode(2048), mode(2049, 2049)] },
    { ...machine, id: 102, name: 'Short cycle', block_count: 10, movement_modes: [mode(20)] },
    { ...machine, id: 103, name: 'Over the limit', block_count: 7, movement_modes: [mode(2049)] },
    { ...machine, id: 104, name: 'Long cycle', block_count: 300000, movement_modes: [mode('1000000000000000000000000000000')] },
  ];
  await page.route('**/catalog.json', route => route.fulfill({ json: { ...catalog, machines } }));
  await page.goto('/?page=pareto');
  const points = page.getByRole('group', { name: 'Machine scatterplot' }).getByRole('button');
  await expect(points).toHaveCount(2);
  await expect(page.getByRole('button', { name: /^At the limit ·/ })).toHaveAccessibleName(/Speed \(blocks\/s\) 0\.01 ·/);
  await expect(page.locator('#pareto-count')).toHaveText('2 plotted · 2 on the frontier · 2 over 2,048 gt/cycle');

  await page.getByLabel('Horizontal axis').selectOption('volume');
  await expect(points).toHaveCount(2);
  await expect(page.locator('#pareto-count')).toContainText('2 over 2,048 gt/cycle');
});

test('models page lists the engines, compares the selected ones and tabulates catalog results', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const models = catalog.models;
  const stats = catalog.stats.filter(stat => stat.engines.length > 1);
  expect(models.length).toBeGreaterThanOrEqual(2);
  expect(stats.length).toBeGreaterThan(0);
  await page.goto('/?page=engines');
  await expect(page.getByRole('heading', { name: 'Simulator engines', level: 1 })).toBeVisible();
  const cards = page.locator('.model-card');
  await expect(cards).toHaveCount(models.length);
  for (const [i, model] of models.entries()) await expect(cards.nth(i)).toContainText(model.label);

  const [firstKey, firstValue] = Object.entries(models[0].properties)[0] ?? [];
  await cards.first().locator('details summary').click();
  await expect(cards.first().locator('details')).toHaveAttribute('open', '');
  await expect(cards.first().locator('.model-properties')).toBeVisible();
  if (firstKey !== undefined) {
    await expect(cards.first().locator('.model-properties dt').first()).toHaveText(firstKey);
    await expect(cards.first().locator('.model-properties dd').first()).toHaveText(firstValue);
  }

  await expect(page.locator('.model-compare-table')).toBeVisible();
  const picks = page.locator('.model-pick');
  const heads = page.locator('.model-results thead tr:nth-child(2) .engine-head');
  await expect(heads).toHaveCount(stats.length * models.length);
  await picks.last().click();
  await expect(picks.last()).toHaveAttribute('aria-pressed', 'false');
  await expect(heads).toHaveCount(stats.length * (models.length - 1));
  for (let i = 0; i < models.length - 1; i++) {
    await expect(heads.nth(i)).toHaveText(models[i % (models.length - 1)].label);
  }

  for (let i = models.length - 2; i >= 1; i--) await picks.nth(i).click();
  await expect(page.getByText('Add at least two engines')).toBeVisible();
  await expect(page.locator('.model-compare-table')).toHaveCount(0);
  await picks.nth(1).click();
  await expect(picks.nth(1)).toHaveAttribute('aria-pressed', 'true');
  await expect(page.locator('.model-compare-table')).toBeVisible();
  await expect(heads).toHaveCount(stats.length * 2);

  const rows = page.locator('.model-results tbody tr');
  await expect(rows).toHaveCount(catalog.machines.length);
  for (const [i, machine] of catalog.machines.entries()) {
    await expect(rows.nth(i).locator('td').first().locator('a')).toHaveAttribute('href', `/?id=${machine.id}`);
  }
  const machine = catalog.machines[0];
  const stat = stats[0];
  for (const [j, model] of models.slice(0, 2).entries()) {
    const skipped = machine.engine_results[model.label]?.errors.some(error => error.startsWith('Skipped:'));
    const ok = machine.verified[stat.id]?.includes(model.label) ?? false;
    const cell = rows.first().locator('td').nth(2 + j);
    if (skipped) await expect(cell).toHaveText('Skipped');
    else await expect(cell).toHaveClass(new RegExp(`\\b${ok ? 'verified' : 'failed'}\\b`));
  }

  await page.locator('#models-disagree-only').check();
  const selectedLabels = [models[0].label, models[1].label];
  const disagreeing = catalog.machines.filter(m => stats.some(st => models.slice(1).some(
    model => selectedLabels.includes(model.label) && !m.verified[st.id]?.includes(model.label)))).length;
  if (disagreeing > 0) await expect(rows).toHaveCount(disagreeing);
  else await expect(page.getByText('No disagreements for the selected engines.')).toBeVisible();
});

test('timeline interleaves milestones and dated machines, with working thumbnails and detail links', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const events = catalog.timeline_events!;
  expect(events.length).toBeGreaterThanOrEqual(9);
  const datedMachines = catalog.machines
    .filter(machine => machine.creation_date !== null)
    .sort((a, b) => a.creation_date! - b.creation_date!);
  const entries = [
    ...events.map(event => ({ title: event.title, timestamp: event.occurred_at })),
    ...datedMachines.map(machine => ({ title: machine.name, timestamp: machine.creation_date! })),
  ].sort((a, b) => a.timestamp - b.timestamp);

  await page.setViewportSize({ width: 390, height: 844 });
  await page.goto('/?page=timeline');
  await expect(page).toHaveTitle('Timeline | Flying Machine DB');
  const titles = page.locator('.timeline-entry h3');
  await expect(titles).toHaveText(entries.slice(0, 24).map(entry => entry.title));
  for (let loaded = 24; loaded < entries.length; loaded += 24) {
    await titles.last().scrollIntoViewIfNeeded();
    await expect(titles).toHaveCount(Math.min(loaded + 24, entries.length));
  }
  await expect(titles).toHaveText(entries.map(entry => entry.title));
  const years = new Set(entries.map(entry => String(new Date(entry.timestamp * 1000).getUTCFullYear())));
  await expect(page.locator('.timeline-year h2')).toHaveText([...years]);
  expect(await page.locator('.timeline-machine img').evaluateAll(images => images.map(image => image.getAttribute('src'))))
    .toEqual(datedMachines.map(machine => machine.thumbnail_url));
  await expect(page.locator('time[datetime="2009-05-13T17:36Z"]')).toContainText('17:36 UTC');
  await expect(page.locator('time[datetime="2011-03-27T23:49:36Z"]')).toContainText('23:49:36 UTC');
  await expect(page.locator('time[datetime="2011-04-19"]')).toHaveText('Apr 19');
  for (const [title, date, url] of [
    ['Slimestone Tech Archive', '2020-10-26T18:48:41Z', 'https://discord.gg/njpAkGb5tc'],
    ['Slimeless Tech Hub', '2024-08-11T08:52:19Z', 'https://discord.gg/D6xSnEQYgu'],
  ]) {
    const entry = page.locator('.timeline-entry').filter({ has: page.getByRole('heading', { name: `${title} Discord server is created`, exact: true }) });
    await expect(entry.locator('time')).toHaveAttribute('datetime', date);
    await expect(entry.getByRole('link')).toHaveAttribute('href', url);
    await expect(page.locator('.site-footer').getByRole('link', { name: `${title} Discord`, exact: true })).toHaveAttribute('href', url);
  }
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(390);

  const machine = datedMachines.at(-1)!;
  const card = page.locator(`.timeline-machine[href="/?id=${machine.id}"]`);
  await card.scrollIntoViewIfNeeded();
  await expect.poll(() => page.evaluate(() => window.scrollY)).toBeGreaterThan(0);
  await expect.poll(() => card.locator('img').evaluate(image => image.naturalWidth)).toBe(640);
  await card.click();
  await expect(page.getByRole('heading', { name: machine.name, level: 1 })).toBeVisible();
  await page.goBack();
  await expect(card).toBeInViewport();
});

test('the theme colors transparent thumbnails and the schematic viewer', async ({ page, request }) => {
  await page.goto('/'); await page.waitForFunction(() => window.fmdbState?.ready);
  const icon = await page.locator('link[rel="icon"]').getAttribute('href');
  expect((await request.get(icon!)).headers()['content-type']).toContain('image/x-icon');
  await expect(page.locator('.brand-mark')).toHaveJSProperty('naturalWidth', 512);

  const thumbnail = page.locator('.thumbnail-link').first();
  const preview = await thumbnail.locator('img').evaluate(async (image: HTMLImageElement) => {
    await image.decode();
    const canvas = document.createElement('canvas');
    canvas.width = image.naturalWidth;
    canvas.height = image.naturalHeight;
    const context = canvas.getContext('2d')!;
    context.drawImage(image, 0, 0);
    const pixels = context.getImageData(0, 0, canvas.width, canvas.height).data;
    let visible = 0;
    for (let i = 3; i < pixels.length; i += 4) {
      if (pixels[i] > 0) visible++;
    }
    return { cornerAlpha: pixels[3], visible };
  });
  expect(preview.cornerAlpha).toBe(0);
  expect(preview.visible).toBeGreaterThan(100);

  await page.addStyleTag({ content: ':root { --background: #30241a; }' });
  await expect(thumbnail).toHaveCSS('background-color', 'rgb(48, 36, 26)');
  await page.locator('.card-open').first().click(); await visibleGeometry(page);
  const colors = await page.locator('#schematic-viewer canvas').evaluate((canvas: HTMLCanvasElement) => {
    const copy = document.createElement('canvas'); copy.width = canvas.width; copy.height = canvas.height;
    const context = copy.getContext('2d')!; context.drawImage(canvas, 0, 0);
    const actual = [...context.getImageData(0, 0, 1, 1).data];
    context.fillStyle = getComputedStyle(document.documentElement).getPropertyValue('--background').trim();
    context.fillRect(0, 0, 1, 1);
    return { actual, expected: [...context.getImageData(0, 0, 1, 1).data] };
  });
  expect(colors.actual).toEqual(colors.expected);
});

test('invalid filters preserve the last successful results', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const matchingIds = new Set(catalog.machines.filter(machine => machine.block_count <= 7).map(machine => machine.id));
  await page.goto('/'); await page.waitForFunction(() => window.fmdbState?.ready);
  const sortedIds = await page.evaluate(() => window.fmdbState!.visibleIds);
  const expected = sortedIds.filter(id => matchingIds.has(id));
  await page.locator('#filter-input').fill('{ block_count: { lte: 7 } }'); await page.locator('#filter-input').press('ControlOrMeta+Enter');
  await expect.poll(() => page.evaluate(() => window.fmdbState!.visibleIds)).toEqual(expected);
  await page.locator('#filter-input').fill('{ unknown_field: { eq: 1 } }'); await page.getByRole('button', { name: 'Apply filter', exact: true }).click();
  await expect(page.locator('#filter-error')).toContainText('unknown filter field');
  expect(await page.evaluate(() => window.fmdbState!.visibleIds)).toEqual(expected);
});

test('a missing preview has an actionable retry and leaves downloads available', async ({ page }) => {
  let fail = true;
  await page.route('**/viewer.litematic', route => fail ? route.fulfill({ status: 404, body: 'Missing' }) : route.continue());
  await page.goto('/?id=3'); await expect(page.locator('#viewer-message')).toContainText('3D preview is unavailable');
  const original = page.waitForEvent('download'); await page.getByRole('link', { name: 'Download original file', exact: true }).click();
  expect((await original).suggestedFilename()).toBe('Bidirectional Horizontal 2 blocks per s by JL2579 [FM-3].schematic');
  fail = false; await page.getByRole('button', { name: 'Retry preview' }).click(); await visibleGeometry(page);
});

test('missing IDs and narrow screens have readable DOM content', async ({ page }) => {
  await page.setViewportSize({ width: 390, height: 844 }); await page.goto('/?id=999999999');
  await expect(page.getByRole('heading', { name: 'Machine not found' })).toBeVisible();
  await page.getByRole('link', { name: 'Catalog', exact: true }).click();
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
      if(Math.abs(p[i]-p[0])+Math.abs(p[i+1]-p[1])+Math.abs(p[i+2]-p[2])>80){left=Math.min(left,x);right=Math.max(right,x);top=Math.min(top,y);bottom=Math.max(bottom,y);}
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

test('detail panels scroll over a viewport-sized preview below the pinned header', async ({ page }) => {
  await page.goto('/?id=3'); await visibleGeometry(page);
  for (const viewport of [{ width: 1280, height: 960 }, { width: 390, height: 844 }]) {
    await page.setViewportSize(viewport); await page.evaluate(() => window.scrollTo(0, 0));
    const viewer = page.locator('#schematic-viewer');
    await expect.poll(async () => {
      const header = (await page.locator('.site-header').boundingBox())!;
      const scene = (await viewer.boundingBox())!;
      return scene.x === 0 && scene.y === header.height && scene.width === viewport.width
        && scene.height === viewport.height - header.height;
    }).toBe(true);
    const before = await viewer.boundingBox();
    const heading = page.locator('.detail-heading');
    const headingBefore = (await heading.boundingBox())!.y;
    await heading.hover(); await page.mouse.wheel(0, 300);
    await expect.poll(() => page.evaluate(() => window.scrollY)).toBeGreaterThan(100);
    expect((await heading.boundingBox())!.y).toBeLessThan(headingBefore - 100);
    expect(await viewer.boundingBox()).toEqual(before);
    expect((await page.locator('.site-header').boundingBox())!.y).toBe(0);
    expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(viewport.width);
    await page.locator('.site-footer').scrollIntoViewIfNeeded();
    await expect(page.getByRole('link', { name: 'Download corresponding source code' })).toBeVisible();
    expect(await viewer.boundingBox()).toEqual(before);
  }
});

test('download matrix offers supported version-format pairs and starts real downloads', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machine = catalog.machines.find(machine => machine.id === 3)!;
  const machineName = machine.name.replace(/[<>:"/\\|?*\x00-\x1f]/g, '_');
  await page.setViewportSize({ width: 390, height: 844 }); await page.goto('/?id=3');
  const table = page.getByRole('table', { name: 'Supported downloads' });
  await expect(table).toBeHidden();
  await expect(page.locator('.exports select')).toHaveCount(0);
  await page.getByText('Download machine', { exact: true }).click();
  await expect(table).toBeVisible();
  await expect(table.getByRole('link')).toHaveCount(machine.exports.length);
  const formats = [...new Set(machine.exports.map(capability => capability.format))];
  for (const version of new Set(machine.exports.map(capability => capability.mc_version))) {
    const row = table.getByRole('row').filter({ has: page.getByRole('rowheader', { name: version, exact: true }) });
    for (const [index, format] of formats.entries()) {
      const cell = row.getByRole('cell').nth(index);
      const capability = machine.exports.find(entry => entry.mc_version === version && entry.format === format);
      if (capability) await expect(cell.getByRole('link')).toHaveAttribute('href', capability.url);
      else { await expect(cell.getByRole('link')).toHaveCount(0); await expect(cell).toHaveText('—'); }
    }
  }
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(390);
  const modern = page.waitForEvent('download'); await page.getByRole('link', { name: 'Download Java 1.20.4 .schem', exact: true }).click();
  expect((await modern).suggestedFilename()).toBe(`${machineName}-1.20.4.schem`);
  const legacy = page.waitForEvent('download'); await page.getByRole('link', { name: 'Download Java 1.12.2 .litematic', exact: true }).click();
  expect((await legacy).suggestedFilename()).toBe(`${machineName}-1.12.2.litematic`);
});

test('records without conversion targets still offer the original file', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const machine = catalog.machines.find(machine => machine.id === 47)!; machine.exports = [];
  await page.route('**/catalog.json', route => route.fulfill({ json: catalog }));
  await page.goto('/?id=47'); await page.getByText('Download machine', { exact: true }).click();
  await expect(page.locator('.exports')).toContainText('No lossless exports are available');
  await expect(page.locator('.export-matrix')).toHaveCount(0);
  const original = page.waitForEvent('download'); await page.getByRole('link', { name: 'Download original file', exact: true }).click();
  expect((await original).suggestedFilename()).toBe(
    'Diagonal Unidirectional Horizontal 4.444 blocks per s by samnrad, MythicalPingu [FM-47].litematic',
  );
});

test('high-DPI previews orbit below the horizon while the machine stays on the right', async ({ browser }) => {
  const context = await browser.newContext({ viewport: { width: 1280, height: 960 }, deviceScaleFactor: 2 });
  try {
    const page = await context.newPage(); await page.goto('http://127.0.0.1:4173/?id=3'); await visibleGeometry(page);
    const canvas = page.locator('#schematic-viewer canvas'), before = await canvas.screenshot();
    const box = (await canvas.boundingBox())!;
    await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2); await page.mouse.down();
    await page.mouse.move(box.x + box.width / 2 + 120, box.y + box.height / 2 + 50, { steps: 12 }); await page.mouse.up();
    await expect.poll(async () => (await canvas.screenshot()).equals(before)).toBe(false);

    const focus = (await page.locator('.viewer-focus-region').boundingBox())!;
    const x = focus.x + focus.width / 2;
    const settledImage = async () => {
      let previous = '';
      await expect.poll(async () => {
        const current = await canvas.evaluate((element: HTMLCanvasElement) => element.toDataURL());
        const settled = current === previous; previous = current; return settled;
      }, { intervals: [100, 200, 400] }).toBe(true);
      return previous;
    };
    // Both upward drags exceed the old upper-hemisphere limit. A clamped camera
    // would produce the same image after the second drag.
    const dragUp = async (distance: number) => {
      await page.mouse.move(x, box.y + box.height * .72); await page.mouse.down();
      await page.mouse.move(x, box.y + box.height * (.72 - distance), { steps: 12 }); await page.mouse.up();
      return settledImage();
    };
    const underside = await dragUp(.24);
    expect(await dragUp(.08)).not.toBe(underside);
    const center = await canvas.evaluate((element: HTMLCanvasElement) => {
      const copy = document.createElement('canvas'); copy.width = element.width; copy.height = element.height;
      const context = copy.getContext('2d')!; context.drawImage(element, 0, 0);
      const pixels = context.getImageData(0, 0, copy.width, copy.height).data;
      let left = copy.width, right = 0;
      for (let y = 0; y < copy.height; y++) for (let x = 0; x < copy.width; x++) {
        const i = (y * copy.width + x) * 4;
        if (Math.abs(pixels[i] - pixels[0]) + Math.abs(pixels[i + 1] - pixels[1]) + Math.abs(pixels[i + 2] - pixels[2]) > 80) {
          left = Math.min(left, x); right = Math.max(right, x);
        }
      }
      return (left + right) / 2 / copy.width;
    });
    expect(center).toBeGreaterThan(.6);
    expect(Math.abs(center * box.width - (x - box.x))).toBeLessThan(50);
  } finally { await context.close(); }
});

test('catalog failures show a reload action', async ({ page }) => {
  await page.route('**/catalog.json', route => route.fulfill({ status: 500, body: 'Unavailable' }));
  await page.goto('/'); await expect(page.locator('#startup')).toContainText('could not be loaded');
  await expect(page.getByRole('button', { name: 'Reload archive' })).toBeVisible();
});
