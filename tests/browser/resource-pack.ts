import { readFile } from 'node:fs/promises';
import { unzipSync } from 'fflate';
import { expect, type Page } from '@playwright/test';
import type { SchematicRenderer } from 'schematic-renderer';

export async function expectProgrammerArtTextures(page: Page) {
  const pack = unzipSync(await readFile('resource-packs/programmer-art.zip'));
  const textures = ['stone', 'observer_front', 'piston_side_sticky'].map(name => ({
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
