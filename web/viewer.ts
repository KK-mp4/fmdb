import type { Machine } from './types';

export function mountViewer(panel: HTMLElement, focus: HTMLElement, machine: Machine, publish: (status: string) => void): () => void {
  let disposed = false, generation = 0;
  let viewer: Awaited<ReturnType<typeof import('./renderer')['createViewer']>> | undefined;
  let observer: ResizeObserver | undefined, request: AbortController | undefined;
  const message = document.createElement('div'); message.id = 'viewer-message'; message.setAttribute('role', 'status');
  const label = document.createElement('span');
  const retry = document.createElement('button'); retry.textContent = 'Retry preview'; retry.type = 'button'; retry.hidden = true;
  message.append(label, retry);
  const status = (text: string, failed = false) => {
    panel.dataset.state = failed ? 'error' : text ? 'loading' : 'ready';
    message.hidden = !text; label.textContent = text; retry.hidden = !failed; publish(text);
  };
  async function load() {
    const ownGeneration = ++generation;
    observer?.disconnect(); request?.abort(); viewer?.dispose(); viewer = undefined;
    panel.replaceChildren(message);
    const canvas = document.createElement('canvas'); canvas.tabIndex = 0;
    const schematicLabel = machine.optimized ? 'optimized' : 'normalized';
    canvas.setAttribute('aria-label', `Interactive ${schematicLabel} schematic. Drag to orbit above, beside, or below the machine and scroll to zoom`);
    canvas.addEventListener('webglcontextlost', () => {
      if (!disposed) status('The graphics context was lost. Retry the preview to reload it.', true);
    });
    panel.prepend(canvas); status('Loading schematic…');
    request = new AbortController();
    try {
      const [module, response] = await Promise.all([import('./renderer'), fetch(machine.viewer_url, { signal: request.signal })]);
      if (!response.ok) throw new Error(`Schematic request failed (${response.status})`);
      const bytes = await response.arrayBuffer();
      if (disposed || ownGeneration !== generation) return;
      const occupiedBlocks = machine.block_palette.reduce((total, entry) => total + entry.count, 0);
      const instance = await module.createViewer(canvas, bytes, true, occupiedBlocks);
      if (disposed || ownGeneration !== generation) { instance.dispose(); return; }
      viewer = instance;
      const frame = module.createViewerLayout(instance);
      const updateLayout = () => {
        const rect = panel.getBoundingClientRect();
        const region = focus.getBoundingClientRect();
        const w = Math.round(rect.width), h = Math.round(rect.height);
        if (w > 0 && h > 0 && region.width > 0 && region.height > 0) {
          frame(w, h, region.left - rect.left, region.top - rect.top, region.width, region.height);
        }
      };
      updateLayout();
      observer = new ResizeObserver(updateLayout);
      observer.observe(panel); observer.observe(focus); status('');
    } catch (error) {
      if (disposed || ownGeneration !== generation) return;
      console.error('Schematic preview failed', error);
      status('The 3D preview is unavailable. Downloads are still available.', true);
    }
  }
  retry.addEventListener('click', () => void load()); void load();
  return () => { disposed = true; generation++; request?.abort(); observer?.disconnect(); viewer?.dispose(); panel.replaceChildren(); };
}
