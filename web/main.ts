import init, { start, filter_ids } from './pkg/fmdb_web.js';

type Viewer = Awaited<ReturnType<typeof import('./renderer')['createViewer']>>;
const container = document.querySelector<HTMLDivElement>('#schematic-viewer')!;
const message = document.querySelector<HTMLDivElement>('#viewer-message')!;
let viewer: Viewer | undefined;
let current = '';
let generation = 0;
let status = '';

function assetUrl(input: string): string {
  const url = new URL(input, location.href);
  if (url.origin !== location.origin) throw new Error('Archive assets must use the same origin');
  return url.href;
}

function hideViewer() {
  if (!current && container.style.display === 'none') return;
  current = ''; generation++; viewer?.dispose(); viewer = undefined;
  container.querySelector('canvas')?.remove();
  container.style.display = 'none'; status = '';
}

async function loadViewer(id: string, url: string) {
  current = id;
  const ownGeneration = ++generation;
  viewer?.dispose(); viewer = undefined;
  container.querySelector('canvas')?.remove();
  const canvas = document.createElement('canvas');
  canvas.tabIndex = 0; canvas.setAttribute('aria-label', 'Interactive normalized schematic; drag to orbit and scroll to zoom');
  container.prepend(canvas);
  status = 'Loading schematic…'; message.textContent = status; message.style.display = 'grid';
  try {
    const [module, response] = await Promise.all([import('./renderer'), fetch(assetUrl(url))]);
    if (!response.ok) throw new Error('The schematic file could not be loaded');
    const bytes = await response.arrayBuffer();
    if (ownGeneration !== generation) return;
    const instance = await module.createViewer(canvas, bytes, true);
    if (ownGeneration !== generation) { instance.dispose(); return; }
    viewer = instance; status = ''; message.style.display = 'none';
  } catch (error) {
    if (ownGeneration !== generation) return;
    console.error('Schematic preview failed', error);
    status = 'The 3D preview is unavailable. Downloads are still available.';
    message.textContent = status; message.style.display = 'grid';
  }
}

Object.assign(window, {
  fmdbBridge: {
    getRoute: () => new URLSearchParams(location.search).get('id') ?? '',
    navigate: (id: string) => {
      const url = new URL(location.href);
      id ? url.searchParams.set('id', id) : url.searchParams.delete('id');
      history.pushState({}, '', url); hideViewer();
    },
    setViewer: (id: string, url: string, x: number, y: number, width: number, height: number) => {
      container.style.display = 'block';
      Object.assign(container.style, { left: `${x}px`, top: `${y}px`, width: `${width}px`, height: `${height}px`,
        position: 'fixed',
        clipPath: `inset(${Math.max(0, 68-y)}px 0px ${Math.max(0, y+height-innerHeight)}px 0px)` });
      const canvas = container.querySelector('canvas');
      if (canvas) { canvas.style.width = '100%'; canvas.style.height = '100%'; }
      if (current !== id) void loadViewer(id, url);
      else if (viewer && (Math.abs(viewer.canvas.width-width)>1 || Math.abs(viewer.canvas.height-height)>1)) viewer.renderManager?.resize(width, height);
    },
    hideViewer,
    viewerStatus: () => status,
    download: (url: string, filename: string) => {
      const anchor = document.createElement('a'); anchor.href = assetUrl(url);
      anchor.download = filename.replace(/[<>:"/\\|?*\x00-\x1f]/g, '_');
      document.body.append(anchor); anchor.click(); anchor.remove();
    },
    formatDate: (timestamp: number) => new Date(timestamp * 1000).toISOString().slice(0,10),
    publishState: (ids: string, filterError: string, route: string) => {
      const visibleIds = JSON.parse(ids);
      Object.assign(window, { fmdbState: { ready: true, visibleIds, filterError, route, viewerStatus: status } });
      const text = filterError || `${visibleIds.length} machines match the filter.`;
      const live = document.querySelector('#archive-status')!;
      if (live.textContent !== text) live.textContent = text;
    },
  },
});
addEventListener('pagehide', hideViewer);

try {
  const response = await fetch('/catalog.json');
  if (!response.ok) throw new Error('Archive catalog could not be loaded');
  const text = await response.text();
  const catalog = JSON.parse(text);
  const navigation = document.querySelector('#machine-index')!;
  for (const machine of catalog.machines) {
    const anchor = document.createElement('a'); anchor.href = `?id=${machine.id}`;
    anchor.textContent = `${machine.name} — ${machine.block_count} blocks`;
    navigation.append(anchor, document.createElement('br'));
  }
  await init();
  await start(document.querySelector<HTMLCanvasElement>('#app-canvas')!, text);
  document.querySelector('#startup')!.remove();
  // The same exported evaluator drives the egui filters and external inspection.
  Object.assign(window, { fmdbFilterIds: (filter: string) => JSON.parse(filter_ids(text, filter)) });
} catch (error) {
  console.error(error);
  const startup = document.querySelector('#startup')!;
  startup.querySelector('p')!.textContent = 'The archive could not be loaded. Reload this page to try again.';
  document.querySelector<HTMLCanvasElement>('#app-canvas')!.style.display = 'none';
}
