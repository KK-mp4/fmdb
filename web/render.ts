import { createViewer } from './renderer';

Object.assign(window, {
  fmdbRender: async () => {
    const response = await fetch('/__fmdb_input');
    if (!response.ok) throw new Error('Thumbnail input unavailable');
    const canvas = document.querySelector<HTMLCanvasElement>('#render-canvas')!;
    const blockCount = Number(response.headers.get('X-FMDB-Block-Count'));
    const renderer = await createViewer(canvas, await response.arrayBuffer(), false, blockCount);
    try {
      const check = document.createElement('canvas');
      check.width = canvas.width;
      check.height = canvas.height;
      const context = check.getContext('2d')!;
      context.drawImage(canvas, 0, 0);
      const pixels = context.getImageData(0, 0, check.width, check.height).data;
      let visible = 0;
      let transparent = 0;
      for (let i = 3; i < pixels.length; i += 4) {
        if (pixels[i] === 0) transparent++;
        else visible++;
      }
      if (visible < 100) throw new Error('Thumbnail contains no visible schematic geometry');
      if (transparent === 0) throw new Error('Thumbnail contains no transparent background');
      const url = canvas.toDataURL('image/webp', 0.92);
      if (!url.startsWith('data:image/webp;base64,')) throw new Error('Browser could not encode WebP');
      return url.substring(url.indexOf(',') + 1);
    } finally {
      renderer.dispose();
    }
  },
});
