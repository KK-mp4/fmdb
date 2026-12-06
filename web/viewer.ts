import type { Machine } from './types';

export function mountViewer(panel: HTMLElement, machine: Machine, publish: (status: string) => void): () => void {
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
    canvas.setAttribute('aria-label', 'Interactive normalized schematic; drag to orbit and scroll to zoom');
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
      const instance = await module.createViewer(canvas, bytes, true);
      if (disposed || ownGeneration !== generation) { instance.dispose(); return; }
      viewer = instance;
      let width = 0, height = 0;
      observer = new ResizeObserver(() => {
        const rect = panel.getBoundingClientRect();
        const w = Math.round(rect.width), h = Math.round(rect.height);
        if (w > 0 && h > 0 && (w !== width || h !== height)) {
          width = w; height = h; instance.renderManager?.resize(w, h);
          // RenderManager.resize updates perspective cameras only. Update the
          // orthographic frustum too, so responsive layouts do not stretch blocks.
          instance.cameraManager.updateAspectRatio(w / h); instance.invalidate();
        }
      });
      observer.observe(panel); status('');
    } catch (error) {
      if (disposed || ownGeneration !== generation) return;
      console.error('Schematic preview failed', error);
      status('The 3D preview is unavailable. Downloads are still available.', true);
    }
  }
  retry.addEventListener('click', () => void load()); void load();
  return () => { disposed = true; generation++; request?.abort(); observer?.disconnect(); viewer?.dispose(); panel.replaceChildren(); };
}
