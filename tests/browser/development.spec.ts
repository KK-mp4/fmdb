import { test, expect, type Response } from '@playwright/test';
import { expectProgrammerArtTextures } from './resource-pack';
import { expectMinecart } from './entities';
import type { SchematicRenderer } from 'schematic-renderer';
import type { Mesh, MeshStandardMaterial, Object3D, OrthographicCamera } from 'three';

test.beforeEach(async ({ page }) => {
  await page.route('https://api.github.com/repos/KK-mp4/fmdb', route => route.fulfill({
    headers: { 'Access-Control-Allow-Origin': '*' },
    json: { stargazers_count: 1234 },
  }));
});

test('open problem document routes and join instructions work in development', async ({ page, request }) => {
  const response = await page.goto('/open-problems');
  expect(response?.headers()['content-type']).toContain('text/html');
  const github = page.getByRole('link', { name: 'GitHub repository, 1,234 stars' });
  await expect(github).toHaveAttribute('href', 'https://github.com/KK-mp4/fmdb');
  await expect(github).toHaveAttribute('target', '_blank');
  await expect(page.locator('.problem-list-link')).toHaveCount(22);
  await expect(page.locator('.problem-list-link[href="/open-problems/2"] .problem-status')).toHaveText('Solved');
  await page.goto('/open-problems/5');
  await expect(page.getByRole('heading', { name: 'Goal', exact: true })).toBeVisible();
  await expect.poll(() => page.getByRole('article').getByRole('img').first()
    .evaluate((image: HTMLImageElement) => image.naturalWidth)).toBeGreaterThan(0);
  await page.goto('/open-problems/13');
  await expect(page.locator('.problem-detail .problem-status')).toHaveText('Open');
  const chart = page.getByRole('img', { name: /445 distinct speeds/ });
  await expect.poll(() => chart.evaluate((image: HTMLImageElement) => image.naturalWidth)).toBeGreaterThan(0);
  await page.goto('/open-problems/14');
  await expect(page.locator('.problem-detail .problem-status')).toHaveText('Solved');
  const diagram = page.getByRole('img', { name: /48 headings from the Farey sequence/ });
  await expect.poll(() => diagram.evaluate((image: HTMLImageElement) => image.naturalWidth)).toBeGreaterThan(0);
  await page.getByRole('link', { name: 'relaxed definition in problem #13' }).click();
  await expect(page).toHaveURL('/open-problems/13#relaxed-definition');
  await expect(page.getByRole('heading', { name: 'Relaxed definition' })).toBeInViewport();
  const instructions = await request.get('/join.txt');
  expect(instructions.ok()).toBe(true);
  expect(instructions.headers()['content-type']).toContain('text/plain');
  expect(await instructions.text()).toContain('https://github.com/Dryhb/Lean-MineCraft-Model/pulls');
});

test('machine 863 renders its saved minecart in the development viewer', async ({ page }) => {
  await expectMinecart(page);
});

test('thumbnail viewer renders and frames every supported mobile entity and disposes its meshes', async ({ page }) => {
  const errors: string[] = [];
  page.on('pageerror', error => errors.push(error.message));
  page.on('console', message => { if (message.type() === 'error') errors.push(message.text()); });
  await page.goto('/?id=3');
  await expect(page.locator('#schematic-viewer')).toHaveAttribute('data-state', 'ready');
  const result = await page.locator('#schematic-viewer canvas').evaluate(async element => {
    const original = (element as HTMLCanvasElement & { schematicRenderer: SchematicRenderer }).schematicRenderer;
    const source = original.schematicManager!.getAllSchematics()[0].schematicWrapper;
    const fixture = new (source.constructor as new () => typeof source)();
    fixture.set_block(0, 0, 0, 'minecraft:stone');
    const kinds = ['minecart', 'chest_minecart', 'hopper_minecart', 'furnace_minecart', 'tnt', 'falling_block', 'falling_block'];
    for (const [index, kind] of kinds.entries()) {
      const nbt = index < 4 ? { Rotation: { List: [{ Float: index * 90 }, { Float: index === 0 ? 15 : 0 }] } }
        : index === 5 ? { BlockState: { Compound: { id: { String: 'minecraft:sand' } } } }
        : index === 6 ? { BlockState: { Compound: { Name: { String: 'minecraft:anvil' },
          Properties: { Compound: { facing: { String: 'east' } } } } } } : {};
      fixture.add_entity(`minecraft:${kind}`, index * 3 + 0.5, 1, 0.5, JSON.stringify(nbt));
    }
    const bytes = fixture.to_litematic(); fixture.free();
    const canvas = document.createElement('canvas'); canvas.style.width = '960px'; canvas.style.height = '480px';
    document.body.append(canvas);
    const rendererUrl = '/renderer.ts';
    const { createViewer } = await import(rendererUrl) as typeof import('../../web/renderer');
    const viewer = await createViewer(canvas, bytes.buffer as ArrayBuffer, false);
    try {
      const group = viewer.schematicManager!.getAllSchematics()[0].group.getObjectByName('mobile-entities')!;
      const image = () => { viewer.renderManager!.render(); return canvas.toDataURL(); };
      const complete = image();
      const visible = group.children.map(entity => {
        entity.visible = false; const changed = image() !== complete; entity.visible = true; return changed;
      });
      const camera = viewer.cameraManager.activeCamera.camera as OrthographicCamera;
      const centers = group.children.map(entity => entity.getWorldPosition(entity.position.clone()).project(camera).toArray());
      const resources = new Set<Object3D | Mesh['geometry'] | MeshStandardMaterial | NonNullable<MeshStandardMaterial['map']>>();
      const disposed = new Set<unknown>();
      const textures: string[] = [];
      group.traverse(object => {
        if (!(object as Mesh).isMesh) return;
        const mesh = object as Mesh;
        resources.add(mesh.geometry);
        for (const material of (Array.isArray(mesh.material) ? mesh.material : [mesh.material]) as MeshStandardMaterial[]) {
          resources.add(material);
          if (material.map) { resources.add(material.map); textures.push(material.map.colorSpace); }
        }
      });
      for (const resource of resources) resource.addEventListener('dispose', () => disposed.add(resource));
      const positions = group.children.map(entity => entity.position.toArray());
      const rotations = group.children.slice(0, 4).map(entity => entity.rotation.toArray().slice(0, 2));
      viewer.dispose();
      return { kinds: group.children.map(entity => entity.userData.entityId), positions, rotations, visible, centers,
        textures, detached: !group.parent, resources: resources.size, disposed: disposed.size };
    } finally { viewer.dispose(); canvas.remove(); }
  });
  expect(result.kinds).toEqual(['minecart', 'chest_minecart', 'hopper_minecart', 'furnace_minecart', 'tnt', 'falling_block', 'falling_block']
    .map(kind => `minecraft:${kind}`));
  expect(result.positions).toEqual(Array.from({ length: 7 }, (_, i) => [i * 3, 1, 0]));
  for (const [index, rotation] of result.rotations.entries()) {
    expect(rotation[0]).toBeCloseTo(index === 0 ? Math.PI / 12 : 0);
    expect(rotation[1]).toBeCloseTo(Math.PI / 2 - index * Math.PI / 2);
  }
  expect(result.visible).toEqual(Array(7).fill(true));
  for (const [x, y] of result.centers) { expect(Math.abs(x)).toBeLessThan(1); expect(Math.abs(y)).toBeLessThan(1); }
  expect(result.textures.length).toBeGreaterThan(0);
  expect(result.textures.every(space => space === 'srgb')).toBe(true);
  expect(result.detached).toBe(true);
  expect(result.disposed).toBe(result.resources);
  expect(errors).toEqual([]);
});

test('development server serves actual WASM and renders the interactive schematic', async ({ page }) => {
  const wasm: Response[] = [], errors: string[] = [];
  page.on('response', response => { if (new URL(response.url()).pathname.endsWith('.wasm')) wasm.push(response); });
  page.on('pageerror', error => errors.push(error.message));
  page.on('console', message => { if (message.type() === 'error') errors.push(message.text()); });
  await page.goto('/?id=3');
  await expect(page.locator('#schematic-viewer')).toHaveAttribute('data-state', 'ready');
  expect(wasm.length).toBeGreaterThanOrEqual(2);
  for (const response of wasm) {
    expect(response.headers()['content-type']).toContain('application/wasm');
    expect([...(await response.body()).subarray(0, 4)]).toEqual([0, 97, 115, 109]);
  }
  const visible = await page.locator('#schematic-viewer canvas').evaluate((canvas: HTMLCanvasElement) => {
    const copy = document.createElement('canvas'); copy.width = canvas.width; copy.height = canvas.height;
    const context = copy.getContext('2d')!; context.drawImage(canvas, 0, 0);
    const pixels = context.getImageData(0, 0, copy.width, copy.height).data;
    let geometry = 0;
    for (let i = 0; i < pixels.length; i += 4) {
      if (Math.abs(pixels[i] - pixels[0]) + Math.abs(pixels[i+1] - pixels[1]) + Math.abs(pixels[i+2] - pixels[2]) > 80) geometry++;
    }
    return geometry;
  });
  expect(visible).toBeGreaterThan(1000); await expectProgrammerArtTextures(page); expect(errors).toEqual([]);
});
