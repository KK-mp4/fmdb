import { readFile } from 'node:fs/promises';
import { unzipSync } from 'fflate';
import { expect, type Page } from '@playwright/test';
import type { SchematicRenderer } from 'schematic-renderer';
import type { BufferGeometry, Material, Mesh } from 'three';

export async function expectProgrammerArtTextures(page: Page) {
  const pack = unzipSync(await readFile('resource-packs/programmer-art.zip'));
  const textures = ['stone', 'observer_front', 'observer_side', 'observer_side_powered', 'piston_side_sticky', 'piston_top_sticky'].map(name => ({
    name, bytes: [...pack[`assets/minecraft/textures/block/${name}.png`]],
  }));
  const results = await page.locator('#schematic-viewer canvas').evaluate(async (element, textures) => {
    const renderer = (element as HTMLCanvasElement & { schematicRenderer: SchematicRenderer }).schematicRenderer;
    const loader = renderer.cubane.getAssetLoader();
    const results = [];
    for (const { name, bytes } of textures) {
      const actual = await loader.getTexturePixels(`block/${name}`);
      const expected = await createImageBitmap(new Blob([new Uint8Array(bytes)], { type: 'image/png' }));
      const canvas = document.createElement('canvas'); canvas.width = expected.width; canvas.height = expected.height;
      const context = canvas.getContext('2d')!; context.drawImage(expected, 0, 0); expected.close();
      const pixels = context.getImageData(0, 0, canvas.width, canvas.height).data;
      results.push({ name, matches: actual?.width === canvas.width && actual.height === canvas.height
        && actual.data.every((value, index) => value === pixels[index]) });
    }
    return results;
  }, textures);
  for (const result of results) expect(result.matches, `${result.name} must use the supplied pack's pixels`).toBe(true);
}

export async function expectVanillaTweaksModels(page: Page) {
  const results = await page.locator('#schematic-viewer canvas').evaluate(async element => {
    const { cubane } = (element as HTMLCanvasElement & { schematicRenderer: SchematicRenderer }).schematicRenderer;
    async function faces(state: string) {
      const block = await cubane.getBlockMesh(`minecraft:${state}`);
      block.updateMatrixWorld(true);
      const faces = [];
      for (const object of block.getObjectsByProperty('isMesh', true)) {
        const mesh = object as Mesh<BufferGeometry, Material>;
        const { position, uv } = mesh.geometry.attributes;
        const vertices = Array.from({ length: position.count }, (_, i) => ({
          position: mesh.position.clone().fromBufferAttribute(position, i).applyMatrix4(mesh.matrixWorld),
          u: uv.getX(i),
        }));
        faces.push({ texture: mesh.material.userData.texturePath, vertices });
      }
      return faces;
    }

    const results = [];
    const outputs = { down: [1, 1], up: [1, -1], east: [0, -1], west: [0, 1], north: [2, 1], south: [2, -1] };
    for (const [facing, [axis, sign]] of Object.entries(outputs)) {
      for (const powered of [false, true]) {
        const state = `observer[facing=${facing},powered=${powered}]`;
        const texture = powered ? 'block/observer_side_powered' : 'block/observer_side';
        const sides = (await faces(state)).filter(face => face.texture === texture);
        const matches = sides.length === 2 && sides.every(({ vertices }) => {
          const arrowEndU = Math.max(...vertices.map(vertex => vertex.u));
          return vertices.every(({ position, u }) => (u === arrowEndU) === (position.getComponent(axis) * sign > 0));
        });
        results.push({ state, matches });
      }
    }
    for (const short of [false, true]) {
      for (const type of ['sticky', 'normal']) {
        const state = `piston_head[facing=north,short=${short},type=${type}]`;
        const back = (await faces(state)).find(({ vertices }) => vertices.every(({ position }) => position.z === -0.25));
        const texture = type === 'sticky' ? 'block/piston_top_sticky' : 'block/piston_top';
        results.push({ state, matches: back?.texture === texture });
      }
    }
    return results;
  });
  for (const { state, matches } of results) expect(matches, state).toBe(true);
}
