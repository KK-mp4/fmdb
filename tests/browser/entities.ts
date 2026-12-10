import { expect, type Page } from '@playwright/test';
import type { SchematicRenderer } from 'schematic-renderer';

export async function expectMinecart(page: Page) {
  await page.goto('/?id=863');
  await expect(page.locator('#schematic-viewer')).toHaveAttribute('data-state', 'ready');
  const result = await page.locator('#schematic-viewer canvas').evaluate(canvas => {
    const renderer = (canvas as HTMLCanvasElement & { schematicRenderer: SchematicRenderer }).schematicRenderer;
    const schematic = renderer.schematicManager!.getAllSchematics()[0];
    const entities = schematic.group.getObjectByName('mobile-entities')!;
    const minecart = entities.getObjectByName('entity_minecart')!;
    const image = () => {
      renderer.renderManager!.render();
      const copy = document.createElement('canvas'); copy.width = canvas.width; copy.height = canvas.height;
      const context = copy.getContext('2d')!; context.drawImage(canvas, 0, 0);
      return context.getImageData(0, 0, copy.width, copy.height).data;
    };
    const before = image(); minecart.visible = false; const without = image(); minecart.visible = true;
    image();
    let changedPixels = 0;
    for (let i = 0; i < before.length; i += 4) {
      if (Math.abs(before[i] - without[i]) + Math.abs(before[i + 1] - without[i + 1])
        + Math.abs(before[i + 2] - without[i + 2]) > 30) changedPixels++;
    }
    return { count: entities.children.length, id: minecart.userData.entityId,
      position: minecart.position.toArray(), changedPixels };
  });
  expect(result.count).toBe(1);
  expect(result.id).toBe('minecraft:minecart');
  expect(result.position).toEqual([2, 1, 0]);
  expect(result.changedPixels).toBeGreaterThan(100);
}
