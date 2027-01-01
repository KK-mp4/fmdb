import init, { filter_ids } from './pkg/fmdb_web.js';
import defaultAvatarUrl from './default-avatar.webp?no-inline';
import { assumedMcjeVersions, type Designer, type Catalog, type Machine, type MovementMode, type StartingStep, type TimelineEvent } from './types';
import { compareMachineSpeed, smallestPinhole, speed, volume } from './metrics';
import { renderReadme } from './about';
import { openProblems } from './open-problems';
import { mountModels } from './models';
import { mountPareto } from './pareto';
import { mountDesigners, type DesignerProfile } from './designers';
import { mountViewer } from './viewer';
import { machineTrophies } from './trophies';
import './style.css';

const root = document.querySelector<HTMLElement>('#app')!;
document.querySelector<HTMLMetaElement>('meta[name="theme-color"]')!.content = getComputedStyle(document.documentElement).getPropertyValue('--background').trim();
const siteHeader = document.querySelector<HTMLElement>('.site-header')!;
const updateHeaderHeight = () => document.documentElement.style.setProperty('--site-header-height', `${siteHeader.getBoundingClientRect().height}px`);
updateHeaderHeight();
new ResizeObserver(updateHeaderHeight).observe(siteHeader);
let catalog: Catalog, machinesById: Map<number, Machine>;
let filteredIds: number[] = [], visibleIds: number[] = [];
let sortMetric = 'date', sortDirection: 1 | -1 = -1;
let filterQuery = '{}', customFilter = '{}', appliedQuery = '{}';
let filterError = '', viewerStatus = '';
let disposePage: (() => void) | undefined;
const resultBatchSize = 24;
const filterStorageKey = 'fmdb.catalog.filter';
const sortStorageKey = 'fmdb.catalog.sort';
const routeId = () => new URLSearchParams(location.search).get('id') ?? '';
const openProblemsRoute = /^\/open-problems(?:\/([a-z0-9-]+))?\/?$/;
const routePage = () => {
  if (/^\/designers\/?$/.test(location.pathname)) return 'designers';
  if (openProblemsRoute.test(location.pathname)) return 'open-problems';
  const requestedPage = new URLSearchParams(location.search).get('page');
  const page = requestedPage === 'models' ? 'engines' : requestedPage;
  return page === 'timeline' || page === 'pareto' || page === 'engines' || page === 'about' ? page : 'catalog';
};
function el<K extends keyof HTMLElementTagNameMap>(tag: K, className = '', text?: string): HTMLElementTagNameMap[K] {
  const node = document.createElement(tag); node.className = className;
  if (text !== undefined) node.textContent = text; return node;
}
function button(text: string, action: () => void, className = '') {
  const node = el('button', className, text); node.type = 'button'; node.addEventListener('click', action); return node;
}
function appendOnScroll<T>(
  container: HTMLElement, items: readonly T[], append: (batch: T[]) => void, key: string, restore: boolean,
) {
  let rendered = 0;
  function appendBatch(size: number) {
    const batch = items.slice(rendered, rendered + size);
    append(batch);
    rendered += batch.length;
    history.replaceState({ ...history.state, listProgress: { key, count: rendered } }, '');
  }

  const progress = restore ? history.state?.listProgress : undefined;
  appendBatch(progress?.key === key ? progress.count : resultBatchSize);
  if (rendered === items.length) return;

  const sentinel = el('div', 'scroll-sentinel');
  sentinel.setAttribute('aria-hidden', 'true');
  const observer = new IntersectionObserver(entries => {
    if (!sentinel.isConnected || !entries.some(entry => entry.isIntersecting)) return;
    appendBatch(resultBatchSize);
    if (rendered === items.length) {
      dispose();
    } else {
      // Check again if the new batch still leaves the sentinel near the viewport.
      observer.unobserve(sentinel);
      observer.observe(sentinel);
    }
  }, { rootMargin: '0px 0px 400px' });
  function dispose() {
    observer.disconnect();
    sentinel.remove();
  }
  container.append(sentinel);
  observer.observe(sentinel);
  return dispose;
}
function link(text: string, url: string, className = '') {
  const node = el('a', className, text); node.href = url; return node;
}
function navigate(event: MouseEvent) {
  if (!catalog || event.button || event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return;
  event.preventDefault();
  history.pushState({}, '', (event.currentTarget as HTMLAnchorElement).href);
  render();
  window.scrollTo(0, 0);
}
function internalLink(text: string, url: string, className = '') {
  const node = link(text, url, className);
  node.addEventListener('click', navigate);
  return node;
}
function archiveLink(text: string, id: number, className = '') {
  return internalLink(text, `/?id=${id}`, className);
}
function designerLink(text: string, designer: Designer, className = '') {
  return internalLink(text, `/designers?id=${designer.id}`, className);
}
function download(text: string, url: string, filename: string, className = '') {
  const node = link(text, url, className); node.download = filename.replace(/[<>:"/\\|?*\x00-\x1f]/g, '_'); return node;
}
function publish() { window.fmdbState = { ready: true, visibleIds: [...visibleIds], filterError, route: routePage() === 'catalog' ? routeId() : routePage(), viewerStatus }; }
const dimensions = (m: Machine) => `${m.size_x} × ${m.size_y} × ${m.size_z}`;
const signed = (v: number) => `${v >= 0 ? '+' : ''}${v}`;
const vector = (m: MovementMode) => `(${signed(m.x)}, ${signed(m.y)}, ${signed(m.z)})`;
function designerName(designer: Designer) {
  const names = [
    designer.display_name, designer.youtube_name, designer.dc_name, designer.mc_name,
    designer.youtube_username, designer.dc_username, designer.mc_uuid,
  ];
  return names.find(name => name?.trim())?.trim() || 'Unknown designer';
}
const designerNames = (m: Machine) => m.designers.map(designerName).join(', ') || 'Unknown designer';
const machineCount = (count: number) => `${count} ${count === 1 ? 'machine' : 'machines'}`;
function designerAvatar(designer: Designer, size: number) {
  const image = el('img', 'designer-avatar');
  image.src = designer.avatar_url || defaultAvatarUrl;
  image.alt = '';
  image.width = size;
  image.height = size;
  return image;
}
const population = (mask: number) => BigInt(mask).toString(2).replaceAll('0', '').length;
const formatSpeed = (value: number) => {
  const fixed = Number(value.toFixed(3));
  return value > 0 && fixed === 0 ? value.toExponential(3) : String(fixed);
};
const buildCostFormat = new Intl.NumberFormat('en', { maximumFractionDigits: 2 });
const formatCreationDate = (timestamp: number) => new Date(timestamp * 1000).toISOString().slice(0, 10);

function machineThumbnail(machine: Machine, alt: string) {
  const image = el('img');
  image.src = machine.thumbnail_url;
  image.alt = alt;
  image.loading = 'lazy';
  image.width = 640;
  image.height = 480;
  return image;
}

type SortOption = { label: string } & (
  { key: (machine: Machine) => number | null | undefined } |
  { compare: typeof compareMachineSpeed }
);

const sortOptions: Record<string, SortOption> = {
  date: { label: 'Creation date', key: machine => machine.creation_date },
  id: { label: 'Archive order', key: machine => machine.id },
  blocks: { label: 'Block count', key: machine => machine.block_count },
  build_cost: { label: 'Build cost', key: machine => machine.build_cost },
  speed: { label: 'Speed (blocks/s)', compare: compareMachineSpeed },
  push: { label: 'Minimal push limit', key: machine => machine.minimal_push_limit },
  volume: { label: 'Volume', key: volume },
  pinhole: { label: 'Pinhole size', key: smallestPinhole },
  directions: { label: 'Direction count', key: machine => machine.direction_count },
  modes: { label: 'Movement mode count', key: machine => machine.movement_mode_count ?? machine.movement_modes.length },
};

function compareSortValues(a: number | null, b: number | null, direction: 1 | -1) {
  if (a === b) return 0;
  if (a === null) return 1;
  if (b === null) return -1;
  return direction * (a - b);
}

function sortIds() {
  const option = sortOptions[sortMetric];
  if ('compare' in option) {
    return [...filteredIds].sort((a, b) => option.compare(machinesById.get(a)!, machinesById.get(b)!, sortDirection));
  }
  const entries = filteredIds.map(id => ({ id, value: option.key(machinesById.get(id)!) ?? null }));
  entries.sort((a, b) => compareSortValues(a.value, b.value, sortDirection));
  return entries.map(entry => entry.id);
}

function readPreference(key: string): Record<string, unknown> | null {
  try {
    const value = JSON.parse(localStorage.getItem(key) ?? 'null');
    return value && typeof value === 'object' ? value : null;
  } catch {
    return null;
  }
}

function savePreference(key: string, value: object) {
  try {
    localStorage.setItem(key, JSON.stringify(value));
  } catch {
    // The site also works when browser storage is unavailable.
  }
}

async function loadRepositoryStars() {
  const key = 'fmdb.github.stars';
  const cached = readPreference(key);
  if (typeof cached?.count === 'number' && typeof cached.fetchedAt === 'number'
      && Date.now() - cached.fetchedAt < 15 * 60 * 1000) {
    return cached.count;
  }

  try {
    const response = await fetch('https://api.github.com/repos/KK-mp4/fmdb');
    if (!response.ok) return;
    const { stargazers_count: count } = await response.json();
    if (!Number.isSafeInteger(count) || count < 0) return;
    savePreference(key, { count, fetchedAt: Date.now() });
    return count;
  } catch {
    // The repository link is available even when GitHub is unreachable.
  }
}

async function showRepositoryStars() {
  const count = await loadRepositoryStars();
  if (count === undefined) return;
  const formatted = count.toLocaleString('en');
  siteHeader.querySelector('#star-count')!.textContent = formatted;
  siteHeader.querySelector<HTMLElement>('.repository-stars')!.hidden = false;
  siteHeader.querySelector('.repository-link')!.setAttribute('aria-label',
    `GitHub repository, ${formatted} ${count === 1 ? 'star' : 'stars'}`);
}

type FilterPreset = [name: string, predicate: string, savedId?: string];

// Keep the Axial query stable so existing saved selections can still be toggled.
const axialPredicate = '{ movement_modes: { some: { or: ['
  + '{ x: { ne: 0 }, y: { eq: 0 }, z: { eq: 0 } }, '
  + '{ x: { eq: 0 }, y: { ne: 0 }, z: { eq: 0 } }, '
  + '{ x: { eq: 0 }, y: { eq: 0 }, z: { ne: 0 } }'
  + '] } } }';

function movementAlignmentPredicate(alignment: string) {
  return `{ movement_modes: { some: { alignment: { eq: "${alignment}" } } } }`;
}

const presetRows: { name: string; options: FilterPreset[]; multiple?: boolean }[] = [
  {
    name: 'MCJE version',
    options: assumedMcjeVersions.map((version, index) => [
      version, `{ assumed_mcje_version_support: { in: ${JSON.stringify(assumedMcjeVersions.slice(0, index + 1))} } }`,
    ]),
  },
  {
    name: 'Directionality',
    options: [
      ['Unidirectional', '{ direction_count: { eq: 1 } }'],
      ['Bidirectional', '{ direction_count: { eq: 2 } }'],
      ['Tridirectional', '{ direction_count: { eq: 3 } }'],
      ['Quadridirectional', '{ direction_count: { eq: 4 } }'],
      ['Multidirectional (5+)', '{ direction_count: { gte: 5 } }'],
    ],
  },
  {
    name: 'Movement alignment',
    options: [
      ['Axial', axialPredicate],
      ['Planar diagonal', movementAlignmentPredicate('planar_diagonal')],
      ['Planar oblique', movementAlignmentPredicate('planar_oblique')],
      ['Spatial diagonal', movementAlignmentPredicate('spatial_diagonal')],
      ['Spatial oblique', movementAlignmentPredicate('spatial_oblique')],
    ],
  },
  {
    name: 'Categories',
    multiple: true,
    options: [
      ['Fast', '{ movement_modes: { some: { speed: { gte: 3.333 } } } }'],
      ['Slimeless', '{ block_palette: { none: { block: { in: ["minecraft:slime_block", "minecraft:honey_block"] } } } }'],
      ['Push-only', '{ block_palette: { none: { block: { eq: "minecraft:sticky_piston" } } } }'],
      ['Slimeball-less', '{ block_palette: { none: { block: { in: ["minecraft:sticky_piston", "minecraft:slime_block"] } } } }'],
      ['No redstone blocks', '{ block_palette: { none: { block: { eq: "minecraft:redstone_block" } } } }'],
      ['One power source', `{ or: [
        { block_palette: {
          some: { block: { eq: "minecraft:redstone_block" }, count: { eq: 1 } },
          none: { block: { in: ["minecraft:observer", "minecraft:detector_rail"] } }
        } },
        { block_palette: {
          some: { block: { eq: "minecraft:observer" }, count: { eq: 1 } },
          none: { block: { in: ["minecraft:redstone_block", "minecraft:detector_rail"] } }
        } },
        { block_palette: {
          some: { block: { eq: "minecraft:detector_rail" }, count: { eq: 1 } },
          none: { block: { in: ["minecraft:redstone_block", "minecraft:observer"] } }
        } }
      ] }`],
      ['Two pistons', `{ or: [
        { block_palette: {
          some: { block: { eq: "minecraft:piston" }, count: { eq: 2 } },
          none: { block: { eq: "minecraft:sticky_piston" } }
        } },
        { block_palette: {
          some: { block: { eq: "minecraft:sticky_piston" }, count: { eq: 2 } },
          none: { block: { eq: "minecraft:piston" } }
        } },
        { and: [
          { block_palette: { some: { block: { eq: "minecraft:piston" }, count: { eq: 1 } } } },
          { block_palette: { some: { block: { eq: "minecraft:sticky_piston" }, count: { eq: 1 } } } }
        ] }
      ] }`],
      ['No entities', '{ entity_count: { eq: 0 } }'],
      ['Directonality ≠ movement modes', '{ movement_mode_count: { ne_field: "direction_count" } }', 'What?'],
      ['Sunlight transparent', `{
        assumed_mcje_version_support: { in: ["Beta 1.7+", "1.5+", "1.8+", "1.11+", "1.12+"] },
        block_palette: { none: { block: { in: [
        "minecraft:redstone_block", "minecraft:observer", "minecraft:redstone_lamp",
        "minecraft:note_block", "minecraft:cobblestone", "minecraft:stone", "minecraft:obsidian",
        "minecraft:bedrock", "minecraft:orange_glazed_terracotta", "minecraft:cyan_glazed_terracotta",
        "minecraft:sand", "minecraft:sandstone", "minecraft:cyan_terracotta"
      ] } } } }`],
      ['Minimal push limit ≤ 3', '{ minimal_push_limit: { lte: 3 } }'],
    ],
  },
];
const activePresets = new Set<FilterPreset>();
const presetsById = new Map(presetRows.flatMap(({ options }) => options.map(preset => [preset[2] ?? preset[0], preset] as const)));
const groupStart = '{ and: [';
const customStart = `${groupStart}\n  `;

function presetPredicates(presets: Iterable<FilterPreset>) {
  return Array.from(presets, ([, predicate]) => predicate);
}

function presetSuffix(predicates: string[]) {
  return `\n  ${predicates.join('\n  ')}\n] }`;
}

function queryWithPresets() {
  const predicates = presetPredicates(activePresets);
  if (!predicates.length) return customFilter;
  const custom = customFilter.trim();
  if (custom && custom !== '{}') return `${customStart}${customFilter}${presetSuffix(predicates)}`;
  if (predicates.length === 1) return predicates[0];
  return `${groupStart}${presetSuffix(predicates)}`;
}

function customQueryPart(query: string, predicates: string[]) {
  if (!predicates.length) return query;
  const suffix = presetSuffix(predicates);
  if (query === `${groupStart}${suffix}` || (predicates.length === 1 && query === predicates[0])) return '{}';
  if (query.startsWith(customStart) && query.endsWith(suffix) && query.length >= customStart.length + suffix.length) {
    return query.slice(customStart.length, -suffix.length);
  }
}

function applyCatalogFilter(query: string) {
  filteredIds = window.fmdbFilterIds!(query);
  appliedQuery = query;
}

function restoreCatalogPreferences() {
  const sort = readPreference(sortStorageKey);
  if (typeof sort?.metric === 'string' && Object.hasOwn(sortOptions, sort.metric)) sortMetric = sort.metric;
  if (sort?.direction === 1 || sort?.direction === -1) sortDirection = sort.direction;

  const saved = readPreference(filterStorageKey);
  if (typeof saved?.query === 'string') {
    try {
      applyCatalogFilter(saved.query);
      const presets = Array.isArray(saved.presets) ? saved.presets.flatMap(id => {
        const preset = typeof id === 'string' ? presetsById.get(id) : undefined;
        return preset ? [preset] : [];
      }) : [];
      const custom = customQueryPart(saved.query, presetPredicates(presets));
      filterQuery = saved.query;
      customFilter = custom ?? saved.query;
      if (custom !== undefined) presets.forEach(preset => activePresets.add(preset));
      return;
    } catch {
      // A saved query can become invalid when the catalog fields change.
    }
  }
  applyCatalogFilter('{}');
}

function filterPanel() {
  const panel = el('section', 'panel filter-panel'); panel.setAttribute('aria-label', 'Filter the archive');
  const label = el('label', 'eyebrow', 'Filter the archive'); label.htmlFor = 'filter-input';
  const input = el('textarea'); input.id = 'filter-input'; input.value = filterQuery; input.rows = 3; input.spellcheck = false;
  input.setAttribute('aria-describedby', 'filter-help filter-error');
  const error = el('p', 'error', filterError); error.id = 'filter-error'; error.setAttribute('role', 'alert'); error.hidden = !filterError;
  const presetButtons = new Map<FilterPreset, HTMLButtonElement>();

  function writeQuery() {
    filterQuery = queryWithPresets();
    input.value = filterQuery;
  }

  input.addEventListener('input', () => {
    filterQuery = input.value;
    const custom = customQueryPart(filterQuery, presetPredicates(activePresets));
    customFilter = custom ?? filterQuery;
    if (custom === undefined) {
      activePresets.clear();
      updatePresetButtons();
    }
  });

  function apply() {
    try {
      applyCatalogFilter(input.value);
      visibleIds = sortIds();
      filterError = '';
      savePreference(filterStorageKey, { query: appliedQuery, presets: Array.from(activePresets, ([name, , id]) => id ?? name) });
    }
    catch (e) { filterError = String(e); }
    error.textContent = filterError; error.hidden = !filterError; input.setAttribute('aria-invalid', String(!!filterError));
    if (!filterError) renderGrid();
    publish();
  }
  input.addEventListener('keydown', event => { if ((event.ctrlKey || event.metaKey) && event.key === 'Enter') { event.preventDefault(); apply(); } });
  const actions = el('div', 'actions');
  actions.append(button('Apply filter', apply, 'primary'), button('Reset', () => {
    customFilter = '{}';
    activePresets.clear();
    updatePresetButtons();
    writeQuery();
    apply();
  }));

  function updatePresetButtons() {
    for (const [preset, control] of presetButtons) {
      control.setAttribute('aria-pressed', String(activePresets.has(preset)));
    }
  }

  const presets = el('div', 'filter-presets');
  for (const { name, options, multiple } of presetRows) {
    const row = el('div', 'filter-preset-row');
    row.setAttribute('role', 'group');
    row.setAttribute('aria-label', name);
    const controls = el('div', 'actions filter-preset-options');
    for (const preset of options) {
      const control = button(preset[0], () => {
        if (!activePresets.delete(preset)) {
          if (!multiple) options.forEach(option => activePresets.delete(option));
          activePresets.add(preset);
        }
        updatePresetButtons();
        writeQuery();
        apply();
      }, 'subtle');
      presetButtons.set(preset, control);
      controls.append(control);
    }
    row.append(el('span', 'muted small', name), controls);
    presets.append(row);
  }
  updatePresetButtons();
  const help = el('details'); help.id = 'filter-help'; help.append(el('summary', '', 'Filter syntax'));
  help.append(el('p', 'muted', 'Presets add their conditions to the query. Editing a preset condition clears the preset selections and keeps the edited query.'));
  help.append(el('p', 'muted', 'Combine fields with and, or, and not. Numbers: eq, ne, in, lt, lte, gt, gte. Text also supports contains and starts_with. Unknown values: is_null.'));
  help.append(el('p', 'muted', 'Use ne_field to match records where two number fields differ.'));
  help.append(el('p', 'muted', 'Designers, movement_modes, and block_palette accept some, none, and every. Transformation masks accept has_all and has_any. Ctrl+Enter applies your filter.'));
  help.append(el('p', 'muted', 'Use speed within movement_modes to compare blocks per second at 20 TPS.'));
  help.append(el('p', 'muted', 'The alignment field within movement_modes accepts "axial", "planar_diagonal", "planar_oblique", "spatial_diagonal", and "spatial_oblique".'));
  panel.append(label, input, actions, presets, error, help); return panel;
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
  select.value = sortMetric;
  select.addEventListener('change', () => {
    sortMetric = select.value;
    applySort();
  });

  const direction = button('', () => {
    sortDirection = sortDirection === 1 ? -1 : 1;
    updateDirection();
    applySort();
  }, 'sort-direction');
  direction.setAttribute('aria-label', 'Sort ascending');
  updateDirection();

  function updateDirection() {
    const ascending = sortDirection === 1;
    direction.textContent = ascending ? '↑' : '↓';
    direction.setAttribute('aria-pressed', String(ascending));
    direction.title = ascending ? 'Sort descending' : 'Sort ascending';
  }

  function applySort() {
    visibleIds = sortIds();
    savePreference(sortStorageKey, { metric: sortMetric, direction: sortDirection });
    renderGrid();
    publish();
  }

  label.append(select);
  const controls = el('div', 'sort-controls');
  controls.append(label, direction);
  heading.append(count, controls);
  const content = el('div'); content.id = 'results-content';
  section.append(heading, content);
  return section;
}

function renderGrid(restore = false) {
  disposePage?.(); disposePage = undefined;
  const section = document.getElementById('results-content')!; section.replaceChildren();
  const count = document.querySelector('#archive-status')!;
  count.textContent = machineCount(visibleIds.length);
  if (!visibleIds.length) { section.append(el('div', 'empty panel', catalog.machines.length ? 'No machines match this filter. Reset it or broaden its conditions.' : 'The archive is ready for its first machine.')); return; }
  const grid = el('div', 'machine-grid');
  section.append(grid);
  const key = JSON.stringify(['catalog', appliedQuery, sortMetric, sortDirection]);
  disposePage = appendOnScroll(section, visibleIds, ids => {
    for (const id of ids) grid.append(machineCard(machinesById.get(id)!));
  }, key, restore);
}
function trophyList(machines: readonly Machine[], linkToMachine = false) {
  const list = el('ul', 'trophy-list');
  list.setAttribute('role', 'list');
  list.setAttribute('aria-label', 'Trophies');
  for (const { id } of machines) {
    for (const title of machineTrophies.get(id) ?? []) {
      const item = el('li');
      const badge = linkToMachine ? archiveLink('', id, 'trophy-badge') : el('span', 'trophy-badge');
      const icon = el('span', 'trophy-icon');
      icon.setAttribute('aria-hidden', 'true');
      badge.append(icon, el('span', '', title));
      item.append(badge);
      list.append(item);
    }
  }
  return list.childElementCount ? list : null;
}

function machineCard(machine: Machine, compact = false) {
  const { id, name, creation_date, movement_modes } = machine;
  const card = el('article', 'machine-card');
  const imageLink = archiveLink('', id, 'thumbnail-link'); imageLink.setAttribute('aria-label', `View ${name}`);
  imageLink.append(machineThumbnail(machine, `Isometric preview of ${name}`));
  const meta = el('p', 'card-meta');
  meta.append(el('span', 'eyebrow', `FM / ${String(id).padStart(4, '0')}`));
  if (creation_date !== null) {
    const date = formatCreationDate(creation_date);
    const time = el('time', 'card-date muted', date);
    time.dateTime = date;
    meta.append(time);
  }
  const content = el('div', 'card-content'); content.append(meta);
  const title = el('h3'); title.append(archiveLink(name, id)); content.append(title, el('p', 'muted card-designer', designerNames(machine)));
  card.append(imageLink, content);
  if (compact) return card;
  const trophies = trophyList([machine]);
  if (trophies) content.append(trophies);
  const stats = el('p', 'card-stats'); stats.append(el('span', '', `${machine.block_count} blocks`), el('span', 'muted', dimensions(machine)));
  const count = machine.movement_mode_count ?? movement_modes.length;
  const shortestCycle = Math.min(...movement_modes.map(m => Number(m.cycle_gt)));
  const cycle = movement_modes.length
    ? `${shortestCycle > Number.MAX_SAFE_INTEGER ? shortestCycle.toExponential(3) : shortestCycle} gt cycle · `
    : '';
  const modes = `${count} movement ${count === 1 ? 'mode' : 'modes'}`;
  content.append(stats, el('p', 'accent small', `${cycle}${modes}`), archiveLink('View machine →', id, 'button card-open'));
  return card;
}

function matchingDesignerProfiles() {
  const profiles = new Map<string, DesignerProfile>();
  for (const designer of catalog.designers) profiles.set(String(designer.id), { designer, contributions: [] });
  for (const machine of matchingMachines()) {
    for (const id of new Set(machine.designers.map(designer => designer.id))) {
      profiles.get(String(id))?.contributions.push(machine);
    }
  }
  return profiles;
}

function renderDesignerProfile(profile?: DesignerProfile) {
  const section = el('section', 'designer-profile');
  section.append(internalLink('← Designers', '/designers', 'back-link'));
  if (!profile) {
    section.append(el('h1', 'designer-profile-title', 'Designer not found'));
    return section;
  }
  const filterLink = catalogFilterLink();
  if (filterLink) section.append(' · ', filterLink);
  const { designer, contributions } = profile;
  const name = designerName(designer);
  document.title = `${name} | Flying Machine DB`;
  const header = el('header', 'designer-profile-header panel');
  const info = el('div');
  info.append(el('h1', '', name), el('p', 'muted', machineCount(contributions.length)));
  header.append(designerAvatar(designer, 64), info);
  const accounts = el('div', 'actions designer-accounts');
  const youtube = designer.youtube_username?.trim().replace(/^@/, '');
  const discord = designer.dc_user_id?.match(/^\d{1,20}$/)?.[0];
  const minecraft = designer.mc_uuid?.trim() || designer.mc_name?.trim();
  for (const [label, url] of [
    ['YouTube', youtube && `https://www.youtube.com/@${encodeURIComponent(youtube)}`],
    ['Discord', discord && `https://discord.com/users/${discord}`],
    ['NameMC', minecraft && `https://namemc.com/profile/${encodeURIComponent(minecraft)}`],
  ] as const) {
    if (!url) continue;
    const account = link(label, url, 'button');
    account.target = '_blank';
    account.rel = 'noopener noreferrer';
    accounts.append(account);
  }
  if (!discord && designer.dc_username) {
    accounts.append(el('span', 'muted small', `Discord · ${designer.dc_username}`));
  }
  if (accounts.childElementCount) info.append(accounts);
  section.append(header);
  const trophies = trophyList(contributions, true);
  if (trophies) {
    const awards = el('section', 'designer-trophies');
    awards.append(el('h2', '', 'Trophies'), trophies);
    section.append(awards);
  }
  section.append(el('h2', '', 'Contributions'));
  if (contributions.length) {
    const grid = el('div', 'machine-grid');
    const newestFirst = [...contributions].sort((a, b) => compareSortValues(a.creation_date, b.creation_date, -1));
    for (const machine of newestFirst) grid.append(machineCard(machine));
    section.append(grid);
  } else {
    const message = filterLink ? 'No credited machines match the catalog filter.' : 'No credited machines yet.';
    section.append(el('p', 'empty panel', message));
  }
  return section;
}

function startingSequences(sequences: StartingStep[][]) {
  const section = el('section', 'starting-sequence');
  const title = el('h2', 'eyebrow', 'Starting sequence');
  title.id = 'starting-sequence-title';
  section.setAttribute('aria-labelledby', title.id);
  section.append(title);
  const multiple = sequences.length > 1;
  const origin = 'Coordinates (x, y, z) are relative to the schematic’s minimum occupied corner.';
  section.append(el('p', 'muted small', multiple ? `Choose one sequence. ${origin}` : origin));
  sequences.forEach((sequence, index) => {
    if (multiple) section.append(el('h3', 'small', `Sequence ${index + 1}`));
    const steps = el('ol', 'small');
    for (const step of [...sequence].sort((a, b) => a.tick - b.tick)) {
      const position = `(${step.pos.join(', ')})`;
      let action: string;
      if (step.action === 'update') {
        action = `Update block at ${position}`;
      } else if (step.action === 'activate') {
        action = step.pulse ? `Pulse piston at ${position}` : `Update block at ${position}`;
      } else if (step.duration === 0) {
        action = `Zero-tick power pulse at ${position}`;
      } else {
        const unit = step.duration === 1 ? 'game tick' : 'game ticks';
        action = `Power ${position} for ${step.duration} ${unit}`;
      }
      steps.append(el('li', '', `Tick ${step.tick} · ${action}`));
    }
    section.append(steps);
  });
  return section;
}

function statistics(machine: Machine) {
  const aside = el('aside', 'statistics'); aside.append(el('h2', 'eyebrow', 'Machine details'));
  const list = el('dl', 'stats');
  const buildCost = machine.build_cost == null ? 'Unavailable' : `${buildCostFormat.format(machine.build_cost)} points`;
  const stats: [string, string | number | null | undefined][] = [
    ['Blocks', machine.block_count], ['Entities', machine.entity_count], ['Build cost', buildCost],
    ['Dimensions', dimensions(machine)],
    ['Direction count', machine.direction_count],
    ['Movement mode count', machine.movement_mode_count ?? machine.movement_modes.length],
    ['Minimal push limit', machine.minimal_push_limit],
    ['Created', machine.creation_date === null ? null : formatCreationDate(machine.creation_date)],
    ['Source data version', machine.source_data_version],
    ['Assumed MCJE version support', machine.assumed_mcje_version_support],
  ];
  for (const [name, value] of stats) {
    if (value != null) list.append(el('dt', '', name), el('dd', '', String(value)));
  }
  aside.append(list);
  const verification = el('details', 'verification');
  verification.append(el('summary', '', 'Verification'));
  for (const stat of catalog.stats) {
    verification.append(el('h3', 'stat-check-title', stat.label));
    const checks = el('ul', 'engine-checks');
    for (const engine of stat.engines) {
      const verified = machine.verified[stat.id]?.includes(engine) ?? false;
      const result = machine.engine_results[engine];
      const skipped = result?.errors.some(error => error.startsWith('Skipped:')) ?? false;
      const notRun = !result && !verified;
      const item = el('li', `engine-check ${skipped || notRun ? 'muted' : verified ? 'verified' : 'failed'}`);
      const state = skipped ? 'Skipped' : verified ? 'Verified' : notRun ? 'Not run' : 'Failed to verify';
      item.append(el('span', 'engine-mark', skipped || notRun ? '—' : verified ? '✓' : '✗'), el('span', 'engine-name', engine), el('span', 'engine-state', state));
      checks.append(item);
    }
    verification.append(checks);
  }
  aside.append(verification);

  if (machine.designers.length) aside.append(el('h2', 'eyebrow', 'Designers'));
  for (const designer of machine.designers) {
    const item = designerLink('', designer, 'designer');
    item.append(designerAvatar(designer, 28), el('span', '', designerName(designer)));
    aside.append(item);
  }
  if (machine.source_url) { const source = link('Original source ↗', machine.source_url); source.target = '_blank'; source.rel = 'noopener noreferrer'; aside.append(source); }
  aside.append(el('h2', 'eyebrow', 'Movement modes'));
  machine.movement_modes.forEach(mode => {
    const box = el('div', 'movement-mode panel');
    box.append(el('p', 'accent mono', `${vector(mode)} / ${mode.cycle_gt} gt`), el('p', 'small', `${formatSpeed(speed(mode))} blocks/s at 20 TPS`));
    if (mode.pinhole_size != null) {
      const unit = mode.pinhole_size === 1 ? 'block' : 'blocks';
      box.append(el('p', 'small', `Pinhole size · ${mode.pinhole_size} ${unit}`));
    }
    const details = el('details'); details.append(el('summary', '', `${population(mode.transformation_mask)} / 48 transformations`), el('code', 'mask', `0x${BigInt(mode.transformation_mask).toString(16).padStart(12, '0')}`));
    const bits = el('div', 'mask-bits');
    for (let bit = 0; bit < 48; bit++) {
      const compatible = !!(BigInt(mode.transformation_mask) & (1n << BigInt(bit)));
      const label = el('span', compatible ? 'compatible' : '', String(bit)); label.title = `Transformation ${bit}: ${compatible ? 'compatible' : 'incompatible'}`; bits.append(label);
    }
    details.append(bits, link('View transformation matrices', '/transformations.json')); box.append(details); aside.append(box);
  });
  const paletteDetails = el('details', 'palette-details'); paletteDetails.append(el('summary', '', 'Normalized block palette'));
  const palette = el('dl', 'palette');
  for (const entry of machine.block_palette) palette.append(el('dt', '', String(entry.count)), el('dd', '', entry.block.replace('minecraft:', '')));
  const provenance = el('details', 'provenance'); provenance.append(el('summary', '', 'File provenance'), el('p', 'small', machine.original_filename), el('code', 'hash', machine.original_sha256));
  paletteDetails.append(palette); aside.append(paletteDetails, provenance); return aside;
}
function exportsPanel(machine: Machine) {
  const section = el('section', 'exports'); section.setAttribute('aria-label', 'Export machine');
  const choices = el('details', 'export-options'); choices.append(el('summary', '', 'Download machine'));
  if (machine.exports.length) {
    const formats = [...new Set(machine.exports.map(e => e.format))];
    const table = el('table', 'export-matrix'); table.append(el('caption', 'muted small', machine.optimized ? 'Supported optimized downloads' : 'Supported downloads'));
    const head = el('thead'), header = el('tr');
    for (const label of ['Java version', ...formats.map(format => `.${format}`)]) {
      const cell = el('th', '', label); cell.scope = 'col'; header.append(cell);
    }
    head.append(header); table.append(head);
    const body = el('tbody');
    for (const version of new Set(machine.exports.map(e => e.mc_version))) {
      const row = el('tr'), label = el('th', '', version); label.scope = 'row'; row.append(label);
      for (const format of formats) {
        const cell = el('td');
        const capability = machine.exports.find(e => e.mc_version === version && e.format === format);
        if (capability) {
          const file = download('↓', capability.url, `${machine.name}-${version}.${format}`, 'matrix-download');
          file.setAttribute('aria-label', `Download Java ${version} .${format}`); file.title = `Download .${format}`; cell.append(file);
        } else {
          cell.textContent = '—'; cell.className = 'muted'; cell.setAttribute('aria-label', 'Not available');
        }
        row.append(cell);
      }
      body.append(row);
    }
    table.append(body); choices.append(table);
    choices.append(el('p', 'muted small', 'File conversion targets. See Verification for simulated game versions.'));
  } else choices.append(el('p', 'muted', 'No lossless exports are available for this record.'));
  section.append(choices, download('Download original file', machine.original_url, machine.catalog_filename, 'button'));
  if (machine.starting_sequence?.length) section.append(startingSequences(machine.starting_sequence));
  return section;
}
type TimelineEntry = { timestamp: number } & ({ machine: Machine } | { event: TimelineEvent });
const timelineDay = new Intl.DateTimeFormat('en', { month: 'short', day: 'numeric', timeZone: 'UTC' });

function timelineDate(date: Date, precision: TimelineEvent['date_precision'] = 'day') {
  const iso = date.toISOString();
  const time = el('time', 'timeline-date', timelineDay.format(date));
  if (precision === 'day') {
    time.dateTime = iso.split('T')[0];
  } else {
    const end = precision === 'minute' ? 16 : 19;
    time.dateTime = `${iso.slice(0, end)}Z`;
    time.append(el('span', 'timeline-time', `${iso.slice(11, end)} UTC`));
  }
  return time;
}

function timelineMachine(machine: Machine) {
  const card = archiveLink('', machine.id, 'timeline-machine panel');
  const info = el('div');
  info.append(el('h3', '', machine.name), el('p', 'muted small', designerNames(machine)));
  const arrow = el('span', 'timeline-arrow', '→');
  arrow.setAttribute('aria-hidden', 'true');
  card.append(machineThumbnail(machine, ''), info, arrow);
  return card;
}

function timelineEvent(event: TimelineEvent) {
  const card = el('article', 'timeline-milestone panel');
  const info = el('div');
  info.append(el('h3', '', event.title));
  if (event.description) info.append(el('p', 'muted small', event.description));
  card.append(info);
  if (event.source_url) {
    const source = link('Source ↗', event.source_url, 'small');
    source.setAttribute('aria-label', `Source for ${event.title}`);
    card.append(source);
  }
  return card;
}

function matchingMachines() {
  return filteredIds.map(id => machinesById.get(id)!);
}

function catalogFilterLink() {
  const query = appliedQuery.trim();
  if (query && query !== '{}') return internalLink('Edit active catalog filter', '/', 'small');
}

function renderTimeline() {
  const timeline = el('section', 'timeline');
  const heading = el('header', 'hero timeline-heading');
  heading.append(el('h1', '', 'Timeline'), el('p', 'muted', 'Minecraft milestones and flying machines in chronological order.'));
  const filterLink = catalogFilterLink();
  if (filterLink) {
    const note = el('p');
    note.append(filterLink);
    heading.append(note);
  }
  timeline.append(heading);

  const entries: TimelineEntry[] = (catalog.timeline_events ?? []).map(event => ({ timestamp: event.occurred_at, event }));
  for (const machine of matchingMachines()) {
    if (machine.creation_date !== null) entries.push({ timestamp: machine.creation_date, machine });
  }
  if (!entries.length) {
    const message = filterLink ? 'No dated machines match the catalog filter.' : 'No dated entries yet.';
    timeline.append(el('p', 'empty panel', message));
    return timeline;
  }
  entries.sort((a, b) => a.timestamp - b.timestamp);

  const years = el('div', 'timeline-years');
  timeline.append(years);
  let currentYear: number | undefined;
  let list: HTMLOListElement | undefined;
  const key = JSON.stringify(['timeline', appliedQuery]);
  disposePage = appendOnScroll(timeline, entries, batch => {
    for (const entry of batch) {
      const date = new Date(entry.timestamp * 1000);
      const year = date.getUTCFullYear();
      if (!list || currentYear !== year) {
        currentYear = year;
        const group = el('section', 'timeline-year');
        list = el('ol', 'timeline-entries');
        group.append(el('h2', '', String(year)), list);
        years.append(group);
      }
      const item = el('li', 'timeline-entry');
      if ('machine' in entry) {
        item.classList.add('timeline-machine-entry');
        item.append(timelineDate(date), timelineMachine(entry.machine));
      } else {
        item.append(timelineDate(date, entry.event.date_precision), timelineEvent(entry.event));
      }
      list.append(item);
    }
  }, key, true);
  return timeline;
}

function problemStatus(solved?: boolean) {
  return el('span', `problem-status ${solved === undefined ? '' : solved ? 'solved' : 'open'}`,
    solved === undefined ? 'Status unavailable' : solved ? 'Solved' : 'Open');
}

function problemDifficulty(difficulty?: number) {
  const label = el('div', 'problem-difficulty');
  label.append(el('span', '', difficulty === undefined ? 'Difficulty unavailable' : `Difficulty ${difficulty}/100`));
  if (difficulty !== undefined) {
    const meter = el('meter');
    meter.min = 0; meter.max = 100; meter.value = difficulty;
    meter.setAttribute('aria-label', 'Difficulty');
    label.append(meter);
  }
  return label;
}

function renderProblemJoin() {
  const section = el('section', 'problem-join panel');
  section.setAttribute('aria-labelledby', 'problem-join-title');
  const heading = el('h2', '', 'Connect your agent'); heading.id = 'problem-join-title';
  const intro = el('p', 'muted', 'Paste this prompt into Codex, Claude Code, Cursor, or another coding agent to start working on a problem.');
  const prompt = `Read ${new URL('/join.txt', location.origin).href} and follow it.`;
  const promptRow = el('div', 'problem-join-prompt');
  const code = el('code', '', prompt);
  const status = el('p', 'muted small'); status.setAttribute('role', 'status');
  const copy = button('Copy prompt', async () => {
    try {
      await navigator.clipboard.writeText(prompt);
      copy.textContent = 'Copied!';
      status.textContent = 'Prompt copied to clipboard.';
    } catch {
      const selection = window.getSelection();
      const range = document.createRange(); range.selectNodeContents(code);
      selection?.removeAllRanges(); selection?.addRange(range);
      status.textContent = 'Could not copy automatically. Select and copy the prompt above.';
    }
  }, 'primary');
  promptRow.append(code, copy);
  const submissions = el('p', 'small muted');
  submissions.append('Submit Lean proofs to ', link('Lean MineCraft Model', 'https://github.com/Dryhb/Lean-MineCraft-Model'),
    ' and working engines via pull request to ', link('fmdb', 'https://github.com/KK-mp4/fmdb'), '.');
  const protocol = link('Read the full instructions ↗', '/join.txt', 'small');
  section.append(heading, intro, promptRow, status, submissions, protocol);
  return section;
}

function renderOpenProblems(slug?: string) {
  const section = el('section', 'open-problems');
  const metadata = new Map((catalog.open_problems ?? []).map(problem => [String(problem.id), problem]));
  if (slug) {
    section.classList.add('problem-detail');
    section.append(internalLink('← Open problems', '/open-problems', 'back-link'));
    const problem = openProblems.get(slug);
    if (!problem) {
      section.append(el('h1', 'problem-content', 'Problem not found'));
      return section;
    }
    document.title = `${problem.title} | Flying Machine DB`;
    const meta = el('div', 'problem-meta');
    meta.append(el('span', 'eyebrow', `Problem #${slug}`), problemStatus(metadata.get(slug)?.solved),
      problemDifficulty(metadata.get(slug)?.difficulty));
    const article = el('article', 'problem-content');
    article.append(problem.content.cloneNode(true));
    section.append(meta, article);
    return section;
  }

  const heading = el('div', 'problem-heading');
  heading.append(el('h1', '', 'Open problems'));
  section.append(heading);
  section.append(el('p', 'muted problem-intro', 'Explore the limits of Minecraft flying machines. Build an engine, prove a bound, or put your agent to work.'));
  section.append(renderProblemJoin());
  if (!openProblems.size) {
    section.append(el('p', 'empty panel', 'No open problems yet.'));
    return section;
  }
  const list = el('ul', 'problem-list');
  const entries = [...openProblems].sort(([a], [b]) => a.localeCompare(b, undefined, { numeric: true }));
  let openCount = 0;
  let closedCount = 0;
  for (const [slug, { title, goal }] of entries) {
    const item = el('li');
    const card = internalLink('', `/open-problems/${slug}`, 'problem-list-link panel');
    const problem = metadata.get(slug);
    if (problem?.solved === false) openCount++;
    if (problem?.solved === true) closedCount++;
    const meta = el('div', 'problem-meta');
    meta.append(el('span', 'eyebrow', `#${slug}`), problemStatus(problem?.solved));
    const preview = goal.length > 190 ? goal.slice(0, 190).replace(/\s+\S*$/, '').replace(/[.,;:!?]+$/, '') + '…' : goal;
    card.append(meta, el('h2', '', title), el('p', 'problem-goal muted', preview || 'Goal coming soon.'), problemDifficulty(problem?.difficulty));
    item.append(card);
    list.append(item);
  }
  heading.append(el('p', 'muted', `${openCount} open · ${closedCount} closed`));
  section.append(list);
  return section;
}

function render() {
  disposePage?.(); disposePage = undefined; viewerStatus = ''; root.replaceChildren();
  document.body.classList.remove('machine-page');
  const route = routeId(), page = routePage();
  const pageTitle = { designers: 'Designers', timeline: 'Timeline', pareto: 'Pareto frontier', 'open-problems': 'Open problems', engines: 'Simulator engines', about: 'About', catalog: '' }[page];
  document.title = pageTitle ? `${pageTitle} | Flying Machine DB` : 'Flying Machine DB';
  document.querySelectorAll<HTMLAnchorElement>('.site-nav a').forEach(item => {
    if (item.dataset.page === page) item.setAttribute('aria-current', 'page');
    else item.removeAttribute('aria-current');
  });
  if (page === 'designers') {
    const profiles = matchingDesignerProfiles();
    if (route) root.append(renderDesignerProfile(profiles.get(route)));
    else disposePage = mountDesigners(root, [...profiles.values()], designerName, designerLink, designerAvatar, catalogFilterLink());
  } else if (page === 'timeline') {
    root.append(renderTimeline());
  } else if (page === 'pareto') {
    disposePage = mountPareto(root, matchingMachines(), machine => machineCard(machine, true), catalogFilterLink());
  } else if (page === 'open-problems') {
    root.append(renderOpenProblems(openProblemsRoute.exec(location.pathname)?.[1]));
    if (location.hash) document.getElementById(location.hash.slice(1))?.scrollIntoView();
  } else if (page === 'engines') {
    mountModels(root, catalog, archiveLink);
  } else if (page === 'about') {
    const about = el('section', 'about-page');
    about.append(el('h1', '', 'About'), renderReadme());
    root.append(about);
  } else if (!route) {
    const hero = el('section', 'hero'); hero.append(el('h1', '', 'A collection in motion.'), el('p', 'muted', 'Explore flying machines with verified movement.'));
    root.append(hero, filterPanel(), resultsSection()); renderGrid(true);
  } else {
    const machine = catalog.machines.find(m => String(m.id) === route);
    if (!machine) root.append(el('h1', '', 'Machine not found'), el('p', 'muted', 'This archive ID is unavailable.'));
    else {
      document.body.classList.add('machine-page');
      const stage = el('div', 'preview-stage');
      const panel = el('div', 'schematic-viewer'); panel.id = 'schematic-viewer'; panel.setAttribute('aria-label', 'Schematic viewer');
      const focus = el('div', 'viewer-focus-region'); focus.setAttribute('aria-hidden', 'true');
      const caption = el('p', 'viewer-caption glass'); caption.append(el('span', 'eyebrow', machine.optimized ? 'Optimized schematic' : 'Normalized schematic'), el('span', 'muted small', 'Drag for a full orbit · scroll to zoom'));
      stage.append(panel, focus, caption);
      const sidebar = el('div', 'detail-sidebar');
      const heading = el('section', 'detail-heading glass');
      heading.append(el('p', 'eyebrow detail-id', `FM / ${String(machine.id).padStart(4, '0')}`), el('h1', 'detail-title', machine.name));
      if (machine.description?.trim()) heading.append(el('p', 'detail-description', machine.description));
      const downloads = exportsPanel(machine); downloads.classList.add('glass');
      const stats = statistics(machine); stats.classList.add('glass');
      sidebar.append(heading, stats, downloads); root.append(stage, sidebar);
      disposePage = mountViewer(panel, focus, machine, status => { viewerStatus = status; publish(); });
    }
  }
  publish();
}
addEventListener('popstate', render);
addEventListener('pagehide', () => disposePage?.());
addEventListener('pageshow', event => { if (event.persisted && catalog) render(); });
document.querySelectorAll<HTMLAnchorElement>('#home-link, .site-nav a').forEach(item => {
  item.addEventListener('click', navigate);
});
void showRepositoryStars();
try {
  const response = await fetch('/catalog.json'); if (!response.ok) throw new Error(`Archive request failed (${response.status})`);
  const catalogText = await response.text(); catalog = JSON.parse(catalogText); await init();
  machinesById = new Map(catalog.machines.map(machine => [machine.id, machine]));
  window.fmdbFilterIds = input => JSON.parse(filter_ids(catalogText, input));
  restoreCatalogPreferences(); visibleIds = sortIds(); render();
} catch (error) {
  console.error(error);
  const startup = el('section', 'empty panel'); startup.id = 'startup'; startup.setAttribute('role', 'alert');
  startup.append(el('h1', '', 'The archive could not be loaded'), el('p', 'muted', 'Reload this page to try again.'), button('Reload archive', () => location.reload())); root.replaceChildren(startup);
}
