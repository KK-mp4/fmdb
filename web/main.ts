import init, { filter_ids } from './pkg/fmdb_web.js';
import type { Catalog, Machine, MovementMode } from './types';
import { mountViewer } from './viewer';
import './style.css';

const root = document.querySelector<HTMLElement>('#app')!;
let catalog: Catalog, machinesById: Map<number, Machine>;
let filteredIds: number[] = [], visibleIds: number[] = [], sortOrder = 'archive';
let filter = '{}', filterError = '', pageNumber = 0, viewerStatus = '';
let disposeViewer: (() => void) | undefined;
const pageSize = 24;
const routeId = () => new URLSearchParams(location.search).get('id') ?? '';
function el<K extends keyof HTMLElementTagNameMap>(tag: K, className = '', text?: string): HTMLElementTagNameMap[K] {
  const node = document.createElement(tag); node.className = className;
  if (text !== undefined) node.textContent = text; return node;
}
function button(text: string, action: () => void, className = '') {
  const node = el('button', className, text); node.type = 'button'; node.addEventListener('click', action); return node;
}
function link(text: string, url: string, className = '') {
  const node = el('a', className, text); node.href = url; return node;
}
function archiveLink(text: string, id: string, className = '') {
  const node = link(text, id ? `?id=${id}` : location.pathname, className);
  node.addEventListener('click', event => {
    if (event.button || event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return;
    event.preventDefault(); const url = new URL(location.href);
    id ? url.searchParams.set('id', id) : url.searchParams.delete('id');
    history.pushState({}, '', url); render(); window.scrollTo(0, 0);
  }); return node;
}
function download(text: string, url: string, filename: string, className = '') {
  const node = link(text, url, className); node.download = filename.replace(/[<>:"/\\|?*\x00-\x1f]/g, '_'); return node;
}
function publish() { window.fmdbState = { ready: true, visibleIds: [...visibleIds], filterError, route: routeId(), viewerStatus }; }
const dimensions = (m: Machine) => `${m.size_x} × ${m.size_y} × ${m.size_z}`;
const signed = (v: number) => `${v >= 0 ? '+' : ''}${v}`;
const vector = (m: MovementMode) => `(${signed(m.x)}, ${signed(m.y)}, ${signed(m.z)})`;
const authors = (m: Machine) => m.authors.map(a => a.dc_name || a.dc_username).join(', ') || 'Unknown author';
const population = (mask: number) => BigInt(mask).toString(2).replaceAll('0', '').length;
const speed = (mode: MovementMode) => 20 * (Math.abs(mode.x) + Math.abs(mode.y) + Math.abs(mode.z)) / mode.cycle_gt;
const formatSpeed = (value: number) => String(Number(value.toFixed(3)));
const creationDate = (machine: Machine) => machine.creation_date;
const blockCount = (machine: Machine) => machine.block_count;
const fastestSpeed = (machine: Machine) => machine.movement_modes.length
  ? Math.max(...machine.movement_modes.map(speed))
  : null;

const sortOptions: Record<string, {
  label: string;
  key?: (machine: Machine) => number | null;
  descending?: boolean;
}> = {
  archive: { label: 'Archive order' },
  'date-desc': { label: 'Creation date (newest first)', key: creationDate, descending: true },
  'date-asc': { label: 'Creation date (oldest first)', key: creationDate },
  'size-asc': { label: 'Block count (fewest first)', key: blockCount },
  'size-desc': { label: 'Block count (most first)', key: blockCount, descending: true },
  'speed-desc': { label: 'Speed (fastest first, m/s)', key: fastestSpeed, descending: true },
  'speed-asc': { label: 'Speed (slowest first, m/s)', key: fastestSpeed },
};

function sortIds() {
  const { key, descending } = sortOptions[sortOrder];
  if (!key) return filteredIds;
  const direction = descending ? -1 : 1;
  const entries = filteredIds.map(id => ({ id, value: key(machinesById.get(id)!) }));
  entries.sort((a, b) => {
    if (a.value === b.value) return 0;
    if (a.value == null) return 1;
    if (b.value == null) return -1;
    return direction * (a.value - b.value);
  });
  return entries.map(entry => entry.id);
}

function directionality(modes: MovementMode[]) {
  return ['Unknown directionality', 'Unidirectional', 'Bidirectional', 'Tridirectional', 'Quadridirectional', 'Pentadirectional', 'Hexadirectional'][modes.length] ?? `${modes.length}-directional`;
}

function filterPanel() {
  const panel = el('section', 'panel filter-panel'); panel.setAttribute('aria-label', 'Filter the archive');
  const label = el('label', 'eyebrow', 'Filter the archive'); label.htmlFor = 'filter-input';
  const input = el('textarea'); input.id = 'filter-input'; input.value = filter; input.rows = 3; input.spellcheck = false;
  input.setAttribute('aria-describedby', 'filter-help filter-error'); input.addEventListener('input', () => { filter = input.value; });
  const error = el('p', 'error', filterError); error.id = 'filter-error'; error.setAttribute('role', 'alert'); error.hidden = !filterError;
  function apply() {
    try {
      filteredIds = window.fmdbFilterIds!(input.value);
      visibleIds = sortIds();
      filterError = '';
      pageNumber = 0;
    }
    catch (e) { filterError = String(e); }
    error.textContent = filterError; error.hidden = !filterError; input.setAttribute('aria-invalid', String(!!filterError));
    renderGrid(); publish();
  }
  input.addEventListener('keydown', event => { if ((event.ctrlKey || event.metaKey) && event.key === 'Enter') { event.preventDefault(); apply(); } });
  const actions = el('div', 'actions');
  actions.append(button('Apply filter', apply, 'primary'), button('Reset', () => { filter = '{}'; input.value = filter; apply(); }), el('span', 'muted', 'Try:'));
  for (const [name, example] of [
    ['Fast engines', '{ movement_modes: { some: { cycle_gt: { lte: 16 } } } }'],
    ['Slime free', '{ block_palette: { none: { block: { eq: "minecraft:slime_block" } } } }'],
  ]) actions.append(button(name, () => { filter = example; input.value = filter; apply(); }, 'subtle'));
  const help = el('details'); help.id = 'filter-help'; help.append(el('summary', '', 'Filter syntax'));
  help.append(el('p', 'muted', 'Combine fields with and, or, and not. Numbers: eq, ne, in, lt, lte, gt, gte. Text also supports contains and starts_with. Unknown values: is_null.'));
  help.append(el('p', 'muted', 'Authors, movement_modes, and block_palette accept some, none, and every. Transformation masks accept has_all and has_any. Ctrl+Enter applies your filter.'));
  panel.append(label, input, actions, error, help); return panel;
}

function resultsSection() {
  const section = el('section'); section.id = 'results'; section.setAttribute('aria-label', 'Machines');
  const heading = el('div', 'results-heading');
  const count = el('h2'); count.id = 'archive-status'; count.setAttribute('role', 'status');
  const label = el('label', 'sort-control muted', 'Sort by');
  const select = el('select');
  for (const [value, { label }] of Object.entries(sortOptions)) {
    const option = el('option', '', label); option.value = value; select.append(option);
  }
  select.value = sortOrder;
  select.addEventListener('change', () => {
    sortOrder = select.value;
    visibleIds = sortIds();
    pageNumber = 0;
    renderGrid();
    publish();
  });
  label.append(select); heading.append(count, label);
  const content = el('div'); content.id = 'results-content';
  section.append(heading, content);
  return section;
}

function renderGrid() {
  const section = document.querySelector('#results-content')!; section.replaceChildren();
  const count = document.querySelector('#archive-status')!;
  count.textContent = `${visibleIds.length} ${visibleIds.length === 1 ? 'machine' : 'machines'}`;
  if (!visibleIds.length) { section.append(el('div', 'empty panel', catalog.machines.length ? 'No machines match this filter. Reset it or broaden its conditions.' : 'The archive is ready for its first machine.')); return; }
  const grid = el('div', 'machine-grid');
  for (const id of visibleIds.slice(pageNumber * pageSize, (pageNumber + 1) * pageSize)) {
    const machine = machinesById.get(id)!, card = el('article', 'machine-card');
    const name = machine.name;
    const imageLink = archiveLink('', String(id), 'thumbnail-link'); imageLink.setAttribute('aria-label', `View ${name}`);
    const image = el('img'); image.src = machine.thumbnail_url; image.alt = `Isometric preview of ${name}`; image.loading = 'lazy'; image.width = 640; image.height = 480; imageLink.append(image);
    const content = el('div', 'card-content'); content.append(el('p', 'eyebrow', `FM / ${String(id).padStart(4, '0')}`));
    const title = el('h3'); title.append(archiveLink(name, String(id))); content.append(title, el('p', 'muted card-author', authors(machine)));
    const stats = el('p', 'card-stats'); stats.append(el('span', '', `${machine.block_count} blocks`), el('span', 'muted', dimensions(machine)));
    const cycle = machine.movement_modes.length ? `${Math.min(...machine.movement_modes.map(m => m.cycle_gt))} gt cycle · ` : '';
    content.append(stats, el('p', 'accent small', `${cycle}${directionality(machine.movement_modes)}`), archiveLink('View machine →', String(id), 'button card-open'));
    card.append(imageLink, content); grid.append(card);
  }
  section.append(grid);
  const pages = Math.ceil(visibleIds.length / pageSize);
  if (pages > 1) {
    const pagination = el('nav', 'actions pagination'); pagination.setAttribute('aria-label', 'Catalog pages');
    const previous = button('Previous', () => { pageNumber--; renderGrid(); }); previous.disabled = pageNumber === 0;
    const next = button('Next', () => { pageNumber++; renderGrid(); }); next.disabled = pageNumber + 1 === pages;
    pagination.append(previous, el('span', 'muted', `Page ${pageNumber + 1} of ${pages}`), next); section.append(pagination);
  }
}
function statistics(machine: Machine) {
  const aside = el('aside', 'statistics'); aside.append(el('h2', 'eyebrow', 'Machine details'));
  const list = el('dl', 'stats');
  for (const [name, value] of [
    ['Archive ID', `#${machine.id}`], ['Blocks', String(machine.block_count)], ['Dimensions', dimensions(machine)],
    ['Created', machine.creation_date === null ? 'Unknown' : new Date(machine.creation_date * 1000).toISOString().slice(0, 10)],
    ['Original format', `.${machine.original_format}`], ['Source data version', machine.source_data_version === null ? 'Unknown' : String(machine.source_data_version)],
    ['Movement verified', `Java ${machine.simulation_version}`],
  ]) list.append(el('dt', '', name), el('dd', '', value));
  aside.append(list, el('h2', 'eyebrow', 'Authors'));
  if (!machine.authors.length) aside.append(el('p', 'muted', 'Unknown'));
  for (const author of machine.authors) {
    const item = el('div', 'author');
    if (author.avatar_url) { const image = el('img'); image.src = author.avatar_url; image.alt = ''; image.width = 32; image.height = 32; item.append(image); }
    const info = el('div'); info.append(el('p', '', author.dc_name || author.dc_username));
    if (author.dc_name) info.append(el('p', 'muted small', author.dc_username));
    if (author.mc_name || author.mc_uuid) info.append(el('p', 'muted small', author.mc_name || author.mc_uuid!));
    item.append(info); aside.append(item);
  }
  if (machine.source_url) { const source = link('Original source ↗', machine.source_url); source.target = '_blank'; source.rel = 'noopener noreferrer'; aside.append(source); }
  aside.append(el('h2', 'eyebrow', 'Movement modes'));
  machine.movement_modes.forEach((mode, index) => {
    const box = el('div', 'movement-mode panel');
    box.append(el('p', 'accent mono', `${vector(mode)} / ${mode.cycle_gt} gt`), el('p', '', `${formatSpeed(speed(mode))} blocks/s at 20 TPS`), el('p', 'muted small', `${population(mode.transformation_mask)} / 48 transformations`));
    const details = el('details'); details.append(el('summary', '', `Transformation mask ${index + 1}`), el('code', 'mask', `0x${BigInt(mode.transformation_mask).toString(16).padStart(12, '0')}`));
    const bits = el('div', 'mask-bits');
    for (let bit = 0; bit < 48; bit++) {
      const compatible = !!(BigInt(mode.transformation_mask) & (1n << BigInt(bit)));
      const label = el('span', compatible ? 'compatible' : '', String(bit)); label.title = `Transformation ${bit}: ${compatible ? 'compatible' : 'incompatible'}`; bits.append(label);
    }
    details.append(bits, link('View transformation matrices', '/transformations.json')); box.append(details); aside.append(box);
  });
  aside.append(el('h2', 'eyebrow', 'Normalized block palette'));
  const palette = el('dl', 'palette');
  for (const entry of machine.block_palette) palette.append(el('dt', '', String(entry.count)), el('dd', '', entry.block.replace('minecraft:', '')));
  const provenance = el('details', 'provenance'); provenance.append(el('summary', '', 'File provenance'), el('p', 'small', machine.original_filename), el('code', 'hash', machine.original_sha256));
  aside.append(palette, provenance); return aside;
}
function exportsPanel(machine: Machine) {
  const section = el('section', 'exports'); section.setAttribute('aria-label', 'Export machine'); section.append(el('h2', '', 'Export machine'));
  const controls = el('div', 'actions');
  const versionLabel = el('label', 'select-label', 'Minecraft version'), version = el('select'); version.id = 'export-version'; version.setAttribute('aria-label', 'Minecraft version');
  for (const value of new Set(machine.exports.map(e => e.mc_version))) { const option = el('option', '', `Java ${value}`); option.value = value; version.append(option); }
  versionLabel.append(version);
  const formatLabel = el('label', 'select-label', 'File format'), format = el('select'); format.id = 'export-format'; format.setAttribute('aria-label', 'File format'); formatLabel.append(format);
  const exportLink = link('Download', '#', 'button primary'); exportLink.id = 'download-export';
  const updateDownload = () => {
    const capability = machine.exports.find(e => e.mc_version === version.value && e.format === format.value); exportLink.hidden = !capability;
    if (capability) { exportLink.href = capability.url; exportLink.download = `${machine.name}-${capability.mc_version}.${capability.format}`.replace(/[<>:"/\\|?*\x00-\x1f]/g, '_'); }
  };
  const updateFormats = () => {
    const previous = format.value; format.replaceChildren();
    for (const value of new Set(machine.exports.filter(e => e.mc_version === version.value).map(e => e.format))) { const option = el('option', '', `.${value}`); option.value = value; format.append(option); }
    if (Array.from(format.options).some(o => o.value === previous)) format.value = previous; updateDownload();
  };
  version.addEventListener('change', updateFormats); format.addEventListener('change', updateDownload); updateFormats();
  if (machine.exports.length) { controls.append(versionLabel, formatLabel, exportLink); section.append(controls); }
  else section.append(el('p', 'muted', 'No lossless exports are available for this record.'));
  section.append(el('p', 'muted small', 'Export targets describe file conversion. Movement is verified only in Java 1.12.2.'), download('Download original file', machine.original_url, machine.original_filename, 'button')); return section;
}
function render() {
  disposeViewer?.(); disposeViewer = undefined; viewerStatus = ''; root.replaceChildren();
  const route = routeId();
  if (!route) {
    const hero = el('section', 'hero'); hero.append(el('h1', '', 'A collection in motion.'), el('p', 'muted', 'Explore flying machines with verified movement in Minecraft Java 1.12.2.'));
    root.append(hero, filterPanel(), resultsSection()); renderGrid();
  } else {
    root.append(archiveLink('← All machines', '', 'button back-link'));
    const machine = catalog.machines.find(m => String(m.id) === route);
    if (!machine) root.append(el('h1', '', 'Machine not found'), el('p', 'muted', 'This archive ID is unavailable.'));
    else {
      root.append(el('p', 'eyebrow detail-id', `FM / ${String(machine.id).padStart(4, '0')}`), el('h1', 'detail-title', machine.name));
      const layout = el('div', 'detail-layout'), content = el('div', 'detail-content');
      const panel = el('div', 'schematic-viewer'); panel.id = 'schematic-viewer'; panel.setAttribute('aria-label', 'Schematic viewer');
      const caption = el('p', 'viewer-caption'); caption.append(el('span', 'eyebrow', 'Normalized schematic'), el('span', 'muted small', 'Drag to orbit · scroll to zoom'));
      content.append(panel, caption, exportsPanel(machine)); layout.append(statistics(machine), content); root.append(layout);
      disposeViewer = mountViewer(panel, machine, status => { viewerStatus = status; publish(); });
    }
  }
  publish();
}
addEventListener('popstate', render);
addEventListener('pagehide', () => disposeViewer?.());
addEventListener('pageshow', event => { if (event.persisted && catalog) render(); });
document.querySelector('#home-link')!.addEventListener('click', event => {
  const mouse = event as MouseEvent;
  if (mouse.button || mouse.metaKey || mouse.ctrlKey || mouse.shiftKey || mouse.altKey) return;
  event.preventDefault(); history.pushState({}, '', location.pathname); render(); window.scrollTo(0, 0);
});
try {
  const response = await fetch('/catalog.json'); if (!response.ok) throw new Error(`Archive request failed (${response.status})`);
  const catalogText = await response.text(); catalog = JSON.parse(catalogText); await init();
  machinesById = new Map(catalog.machines.map(machine => [machine.id, machine]));
  window.fmdbFilterIds = input => JSON.parse(filter_ids(catalogText, input));
  visibleIds = filteredIds = window.fmdbFilterIds('{}'); render();
} catch (error) {
  console.error(error);
  const startup = el('section', 'empty panel'); startup.id = 'startup'; startup.setAttribute('role', 'alert');
  startup.append(el('h1', '', 'The archive could not be loaded'), el('p', 'muted', 'Reload this page to try again.'), button('Reload archive', () => location.reload())); root.replaceChildren(startup);
}
