import { test, expect, type Response } from '@playwright/test';
import { expectProgrammerArtTextures } from './resource-pack';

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
