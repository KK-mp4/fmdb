import { test, expect, type Page } from '@playwright/test';
import type { Catalog } from '../../web/types';

async function expectViewportFit(page: Page) {
  const bounds = await page.evaluate(() => {
    const header = document.querySelector('.site-header')!.getBoundingClientRect();
    const chart = document.querySelector('.designer-chart')!.getBoundingClientRect();
    const footer = document.querySelector('.site-footer')!.getBoundingClientRect();
    const surface = document.querySelector('.designer-chart-surface')!.getBoundingClientRect();
    const headerStyle = getComputedStyle(document.querySelector('.site-header')!);
    const footerStyle = getComputedStyle(document.querySelector('.site-footer')!);
    return { headerBottom: header.bottom, chartTop: chart.top, chartBottom: chart.bottom,
      footerTop: footer.top, footerBottom: footer.bottom, height: innerHeight, width: innerWidth,
      surfaceTop: surface.top, surfaceBottom: surface.bottom, surfaceWidth: surface.width,
      headerBlur: headerStyle.backdropFilter, footerBlur: footerStyle.backdropFilter,
      documentWidth: document.documentElement.scrollWidth, documentHeight: document.documentElement.scrollHeight };
  });
  expect(bounds.chartTop).toBe(0);
  expect(bounds.chartBottom).toBeCloseTo(bounds.height, 0);
  expect(bounds.surfaceTop).toBe(0);
  expect(bounds.surfaceBottom).toBeCloseTo(bounds.height, 0);
  expect(bounds.surfaceWidth).toBe(bounds.width);
  expect(bounds.headerBlur).toMatch(/blur\(/);
  expect(bounds.footerBlur).toMatch(/blur\(/);
  expect(bounds.footerBottom).toBeCloseTo(bounds.height, 0);
  expect(bounds.documentWidth).toBe(bounds.width);
  expect(bounds.documentHeight).toBe(bounds.height);
  const visible = await page.locator('.designer-bubble').evaluateAll(anchors => {
    const header = document.querySelector('.designer-chart-heading')!.getBoundingClientRect();
    const tools = document.querySelector('.designer-chart-tools')!.getBoundingClientRect();
    return anchors.every(anchor => {
      const box = anchor.getBoundingClientRect();
      return box.width > 0 && box.left >= 0 && box.right <= innerWidth && box.top >= header.bottom && box.bottom <= tools.top;
    });
  });
  expect(visible).toBe(true);
}

test('trophies appear on machine cards and link to the awarded builds on designer profiles', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const slimelessTrophies = ['First slimeless flying machine', 'First slimeless upwards flying machine'];
  const pushLimitTrophy = 'First minimal push limit 2 flying machine';
  await page.goto('/');
  await page.locator('#filter-input').fill('{ id: { in: [20, 21, 1163] } }');
  await page.getByRole('button', { name: 'Apply filter' }).click();
  const card = (id: number) => page.locator('.machine-card', { has: page.locator(`h3 a[href="/?id=${id}"]`) });
  const trophies = (id: number) => card(id).getByRole('list', { name: 'Trophies' });
  await expect(trophies(20).getByRole('listitem')).toHaveText(slimelessTrophies);
  await expect(card(21)).toBeVisible();
  await expect(trophies(21)).toHaveCount(0);
  await expect(trophies(1163).getByRole('listitem')).toHaveText([pushLimitTrophy]);

  await page.setViewportSize({ width: 320, height: 720 });
  const slimeless = catalog.machines.find(machine => machine.id === 20)!;
  await page.goto(`/designers?id=${slimeless.designers[0].id}`);
  const profileTrophies = page.locator('.designer-trophies').getByRole('list', { name: 'Trophies' });
  for (const name of slimelessTrophies) {
    await expect(profileTrophies.getByRole('link', { name, exact: true })).toHaveAttribute('href', '/?id=20');
  }
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(320);

  const coDesigners = catalog.machines.find(machine => machine.id === 1163)!.designers;
  expect(coDesigners.length).toBeGreaterThan(1);
  for (const designer of coDesigners) {
    await page.goto(`/designers?id=${designer.id}`);
    await expect(profileTrophies.getByRole('link', { name: pushLimitTrophy })).toHaveAttribute('href', '/?id=1163');
  }
  await profileTrophies.getByRole('link', { name: pushLimitTrophy }).click();
  await expect(page).toHaveURL('/?id=1163');
});

test('saved filters control designer visibility, bubble size, and trophies', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const [designer, collaborator] = catalog.machines.find(machine => machine.id === 1163)!.designers;
  const bubble = (id: number) => page.locator(`.designer-bubble[href="/designers?id=${id}"]`);
  const primary = bubble(designer.id), secondary = bubble(collaborator.id);
  const apply = async (query: string) => {
    await page.locator('#filter-input').fill(query);
    await page.getByRole('button', { name: 'Apply filter' }).click();
    await page.getByRole('link', { name: 'Designers', exact: true }).click();
  };
  await page.goto('/');
  await apply('{ id: { in: [381, 1163] } }');
  await page.reload();
  await expect(page.locator('.designer-bubble')).toHaveCount(2);
  await expect(primary).toHaveAccessibleName(/1 trophy · 2 machines$/);
  await expect(secondary).toHaveAccessibleName(/1 trophy · 1 machine$/);
  const first = (await primary.boundingBox())!, second = (await secondary.boundingBox())!;
  expect(first.width ** 2 / second.width ** 2).toBeCloseTo(2, 2);
  for (const [anchor, box] of [[primary, first], [secondary, second]] as const) {
    const icon = (await anchor.locator('.trophy-icon').boundingBox())!;
    expect(icon.width / box.width).toBeCloseTo(0.28, 2);
    expect(icon.x).toBeGreaterThan(box.x + box.width / 2);
    expect(icon.y).toBeLessThan(box.y + box.height / 2);
  }
  await primary.click();
  await expect(page.locator('.designer-profile .machine-card')).toHaveCount(2);
  await expect(page.locator('.designer-trophies a')).toHaveAttribute('href', '/?id=1163');
  await page.getByRole('link', { name: 'Edit active catalog filter' }).click();
  await apply('{ id: { eq: 381 } }');
  await expect(page.locator('.designer-bubble')).toHaveCount(1);
  await expect(primary.locator('.trophy-icon')).toHaveCount(0);
  await primary.click();
  await expect(page.locator('.designer-trophies')).toHaveCount(0);
  await expect(page.locator('.designer-profile .machine-card')).toHaveCount(1);
});

test('designer bubble area represents contributions, with hover names and database avatars', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  await page.goto('/designers');
  const bubbles = page.locator('.designer-bubble');
  const credited = catalog.designers.filter(designer => catalog.machines.some(machine => machine.designers.some(credit => credit.id === designer.id)));
  await expect(bubbles).toHaveCount(credited.length);
  await expectViewportFit(page);
  const areas = await bubbles.evaluateAll(anchors => anchors.map(anchor => {
    const box = anchor.getBoundingClientRect();
    return { id: Number(new URL((anchor as HTMLAnchorElement).href).searchParams.get('id')), area: box.width * box.height };
  }));
  const units = areas.map(({ id, area }) => area / catalog.machines.filter(machine => machine.designers.some(credit => credit.id === id)).length);
  for (const unit of units) expect(unit / units[0]).toBeCloseTo(1, 2);
  const boxes = await bubbles.evaluateAll(anchors => anchors.map(anchor => {
    const { left, right, top, bottom } = anchor.getBoundingClientRect();
    return { left, right, top, bottom };
  }));
  for (let i = 0; i < boxes.length; i++) for (let j = i + 1; j < boxes.length; j++) {
    const a = boxes[i], b = boxes[j];
    expect(a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top).toBe(true);
  }
  for (const username of ['JL2579', 'Mxi10', 'UsernameAccount']) {
    const designer = catalog.designers.find(entry => entry.mc_name === username)!;
    expect(designer.avatar_url).toBeTruthy();
    const image = page.locator(`.designer-bubble[href="/designers?id=${designer.id}"] img`);
    await expect(image).toHaveAttribute('src', designer.avatar_url!);
    await expect.poll(() => image.evaluate(image => (image as HTMLImageElement).naturalWidth)).toBe(16);
  }
  const fallback = credited.find(designer => !designer.avatar_url)!;
  await expect(page.locator(`.designer-bubble[href="/designers?id=${fallback.id}"] img`)).toHaveAttribute('src', /default-avatar.*\.webp$/);
  const named = catalog.designers.find(designer => designer.mc_name === 'UsernameAccount')!;
  const anchor = page.locator(`.designer-bubble[href="/designers?id=${named.id}"]`);
  await anchor.hover();
  await expect(page.getByRole('tooltip')).toContainText(named.youtube_name!);
  await expect(page.getByRole('tooltip')).toContainText('UsernameAccount');
  await page.mouse.move(0, 0);
  await expect(page.getByRole('tooltip')).toBeHidden();
  await anchor.focus();
  await expect(page.getByRole('tooltip')).toBeVisible();
  await anchor.press('Enter');
  await expect(page).toHaveURL(`/designers?id=${named.id}`);
  await expect(page.locator('body')).not.toHaveClass(/designers-page/);
});

test('designer chart zooms, pans without opening profiles, resets, and fits mobile screens', async ({ page }) => {
  await page.goto('/designers');
  const layer = page.locator('.designer-chart-bubbles');
  const bubble = page.locator('.designer-bubble').first();
  await expect(bubble).toBeVisible();
  const initial = await layer.getAttribute('style');
  const original = (await bubble.boundingBox())!;
  await page.getByRole('button', { name: 'Zoom in', exact: true }).click();
  expect((await bubble.boundingBox())!.width / original.width).toBeCloseTo(1.5, 2);
  await page.getByRole('button', { name: 'Zoom out', exact: true }).click();
  expect((await bubble.boundingBox())!.width).toBeCloseTo(original.width, 0);
  await bubble.hover();
  await page.mouse.wheel(0, -300);
  await expect.poll(async () => (await bubble.boundingBox())!.width).toBeGreaterThan(original.width);
  await page.getByRole('button', { name: 'Fit all' }).click();
  await expect(layer).toHaveAttribute('style', initial!);
  const center = (await bubble.boundingBox())!;
  await page.mouse.move(center.x + center.width / 2, center.y + center.height / 2);
  await page.mouse.down();
  await page.mouse.move(center.x + center.width / 2 + 70, center.y + center.height / 2 + 35, { steps: 8 });
  await page.mouse.up();
  await expect(page).toHaveURL('/designers');
  expect((await bubble.boundingBox())!.x - center.x).toBeCloseTo(70, 0);
  await page.getByRole('button', { name: 'Fit all' }).click();
  const surface = page.getByRole('group', { name: 'Designer bubbles', exact: true });
  await surface.focus();
  await surface.press('+');
  expect((await bubble.boundingBox())!.width / original.width).toBeCloseTo(1.5, 2);
  await surface.press('0');
  await expectViewportFit(page);
  for (const width of [375, 320]) {
    await page.setViewportSize({ width, height: 720 });
    await expect(bubble).toBeVisible();
    await expectViewportFit(page);
  }
  await page.getByRole('navigation').getByRole('link', { name: 'Catalog', exact: true }).click();
  await expect(page.locator('body')).not.toHaveClass(/designers-page/);
  await page.goBack();
  await expect(page.locator('.designer-bubble').first()).toBeVisible();
  await expectViewportFit(page);
});

test('designer chart handles missing credits and broken custom avatars', async ({ page, request }) => {
  const catalog: Catalog = await (await request.get('/catalog.json')).json();
  const designer = catalog.designers.find(entry => catalog.machines.some(machine => machine.designers.some(credit => credit.id === entry.id)))!;
  designer.avatar_url = '/missing-designer-avatar.webp';
  catalog.designers.push({ ...designer, id: 999999, mc_name: 'Uncredited' });
  await page.route('**/catalog.json', route => route.fulfill({ json: catalog }));
  await page.goto('/designers');
  await expect(page.locator(`.designer-bubble[href="/designers?id=${designer.id}"] img`)).toHaveAttribute('src', /default-avatar.*\.webp$/);
  await expect(page.locator('.designer-bubble[href="/designers?id=999999"]')).toHaveCount(0);
  catalog.machines = [];
  await page.reload();
  await expect(page.getByText('No credited designers in the archive yet.')).toBeVisible();
  await expect(page.locator('.designer-bubble')).toHaveCount(0);
});

test('designer bubbles support touch pinch, pan, and tap navigation', async ({ browser, baseURL }) => {
  const context = await browser.newContext({ baseURL, viewport: { width: 375, height: 720 }, hasTouch: true });
  try {
    const page = await context.newPage();
    await page.goto('/designers');
    const bubble = page.locator('.designer-bubble').first();
    await expect(bubble).toBeVisible();
    const original = (await bubble.boundingBox())!;
    const surface = (await page.locator('.designer-chart-surface').boundingBox())!;
    const x = surface.x + surface.width / 2, y = surface.y + surface.height / 2;
    const client = await context.newCDPSession(page);
    const touches = (span: number) => [
      { x: x - span, y, id: 1 }, { x: x + span, y, id: 2 },
    ];
    await client.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: touches(35) });
    for (const span of [45, 55, 65, 75]) {
      await client.send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: touches(span) });
    }
    await client.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
    expect((await bubble.boundingBox())!.width / original.width).toBeGreaterThan(1.9);
    await expect(page).toHaveURL('/designers');
    await page.getByRole('button', { name: 'Fit all' }).tap();
    const center = (await bubble.boundingBox())!;
    const start = { x: center.x + center.width / 2, y: center.y + center.height / 2, id: 1 };
    await client.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [start] });
    for (const dx of [15, 30, 45, 60]) {
      await client.send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [{ ...start, x: start.x + dx }] });
    }
    await client.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
    await expect(page).toHaveURL('/designers');
    expect((await bubble.boundingBox())!.x - center.x).toBeGreaterThan(40);
    await page.getByRole('button', { name: 'Fit all' }).tap();
    const href = (await bubble.getAttribute('href'))!;
    await bubble.tap();
    await expect(page).toHaveURL(href);
  } finally {
    await context.close();
  }
});
