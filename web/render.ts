import { createViewer } from './renderer';

Object.assign(window, {
  fmdbRender: async () => {
    const response = await fetch('/__fmdb_input');
    if (!response.ok) throw new Error('Thumbnail input unavailable');
    const canvas = document.querySelector<HTMLCanvasElement>('#render-canvas')!;
    const blockCount = Number(response.headers.get('X-FMDB-Block-Count'));
    const renderer = await createViewer(canvas, await response.arrayBuffer(), false, blockCount);
    renderer.renderManager?.render();
    const check = document.createElement('canvas'); check.width = 640; check.height = 480;
    const context = check.getContext('2d')!; context.drawImage(canvas, 0, 0);
    const pixels = context.getImageData(0, 0, 640, 480).data;
    let different = 0;
    for (let i = 4; i < pixels.length; i += 4) {
      if (Math.abs(pixels[i]-pixels[0]) + Math.abs(pixels[i+1]-pixels[1]) + Math.abs(pixels[i+2]-pixels[2]) > 30) different++;
    }
    if (different < 100) { renderer.dispose(); throw new Error('Thumbnail contains no visible schematic geometry'); }
    const url = canvas.toDataURL('image/webp', 0.92);
    renderer.dispose();
    if (!url.startsWith('data:image/webp;base64,')) throw new Error('Browser could not encode WebP');
    return url.substring(url.indexOf(',') + 1);
  },
});
