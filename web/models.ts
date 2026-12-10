import type { Catalog, EngineModel, EngineResult, Machine, MovementMode, StatInfo } from './types';

const supportLabel = { full: 'Supported', partial: 'Partial', none: 'Not supported' } as const;

function el<K extends keyof HTMLElementTagNameMap>(tag: K, className = '', text?: string): HTMLElementTagNameMap[K] {
  const node = document.createElement(tag); node.className = className;
  if (text !== undefined) node.textContent = text; return node;
}
const chips = (names: string[]) => {
  const list = el('ul', 'model-chips');
  for (const name of names) list.append(el('li', '', name));
  return list;
};
function badge(support: keyof typeof supportLabel) {
  return el('span', `model-support ${support}`, supportLabel[support]);
}
function section(title: string, intro?: string) {
  const node = el('section', 'models-section');
  node.append(el('h2', '', title));
  if (intro) node.append(el('p', 'muted small', intro));
  return node;
}

/** One card: what the engine is, with a dropdown for everything it can and cannot do. */
function modelCard(model: EngineModel, selected: boolean, onToggle: (selected: boolean) => void) {
  const card = el('article', 'model-card panel');
  const head = el('header', 'model-card-head');
  const titles = el('div');
  titles.append(el('h3', '', model.label), el('p', 'muted small', `${model.name} · ${model.game_version}`));
  const pick = el('button', 'model-pick');
  pick.type = 'button';
  const show = (on: boolean) => {
    pick.setAttribute('aria-pressed', String(on));
    pick.textContent = on ? '✓ In comparison' : 'Add to comparison';
    card.classList.toggle('selected', on);
  };
  let on = selected; show(on);
  pick.addEventListener('click', () => { on = !on; show(on); onToggle(on); });
  head.append(titles, pick);
  card.append(head, el('p', 'small', model.summary));

  const details = el('details', 'model-details');
  details.append(el('summary', '', 'Details'));
  const properties = el('dl', 'model-properties');
  for (const [key, value] of Object.entries(model.properties)) properties.append(el('dt', '', key), el('dd', '', value));
  const features = el('ul', 'model-features');
  for (const feature of model.features) {
    const item = el('li');
    item.append(badge(feature.support), el('span', 'model-feature-name', feature.name));
    if (feature.note) item.append(el('span', 'muted small', feature.note));
    features.append(item);
  }
  const limits = el('ul', 'model-limits');
  for (const limit of model.limits) limits.append(el('li', 'small', limit));
  details.append(
    properties, el('h4', 'eyebrow', 'Blocks fmdb can give it'), chips(model.blocks),
    el('h4', 'eyebrow', 'Features'), features, el('h4', 'eyebrow', 'Limits'), limits,
  );
  card.append(details);
  return card;
}

/** Only what differs between the selected models: what they all share is not listed. */
function comparison(models: EngineModel[]) {
  const node = el('div', 'model-compare');
  if (models.length < 2) {
    node.append(el('p', 'muted', 'Add at least two engines to the comparison to see how they differ.'));
    return node;
  }
  const table = el('table', 'model-compare-table');
  const header = el('tr'); header.append(el('th', '', ''));
  for (const model of models) header.append(el('th', '', model.label));
  table.append(el('thead')); table.tHead!.append(header);
  const body = el('tbody'); table.append(body);
  const group = (title: string) => {
    const row = el('tr', 'model-compare-group'); const cell = el('th', '', title); cell.colSpan = models.length + 1; row.append(cell); body.append(row);
  };
  const row = (name: string, cells: Node[]) => {
    const tr = el('tr'); tr.append(el('th', '', name));
    for (const cell of cells) { const td = el('td'); td.append(cell); tr.append(td); }
    body.append(tr);
  };

  const keys = [...new Set(models.flatMap(model => Object.keys(model.properties)))];
  const differing = keys.filter(key => new Set(models.map(model => model.properties[key] ?? '')).size > 1);
  if (differing.length) {
    group('Properties');
    for (const key of differing) row(key, models.map(model => document.createTextNode(model.properties[key] ?? '–')));
  }

  const blockSets = models.map(model => new Set(model.blocks));
  const allBlocks = [...new Set(models.flatMap(model => model.blocks))];
  const uneven = allBlocks.filter(block => !blockSets.every(set => set.has(block)));
  if (uneven.length) {
    group('Blocks');
    row('Only in some engines', models.map((_, i) => chips(uneven.filter(block => blockSets[i].has(block)))));
  }

  const featureIds = [...new Set(models.flatMap(model => model.features.map(feature => feature.id)))];
  const features = featureIds.filter(id => {
    const found = models.map(model => model.features.find(feature => feature.id === id));
    return new Set(found.map(feature => feature?.support ?? 'none')).size > 1;
  });
  if (features.length) {
    group('Features');
    for (const id of features) {
      const name = models.flatMap(model => model.features).find(feature => feature.id === id)!.name;
      row(name, models.map(model => {
        const feature = model.features.find(item => item.id === id);
        const cell = el('div', 'model-feature-cell');
        cell.append(badge(feature?.support ?? 'none'));
        if (feature?.note) cell.append(el('span', 'muted small', feature.note));
        return cell;
      }));
    }
  }

  group('Limits');
  row('Limits', models.map(model => {
    const list = el('ul', 'model-limits');
    for (const limit of model.limits) list.append(el('li', 'small', limit));
    return list;
  }));
  node.append(table);
  return node;
}

const modeKey = (mode: Pick<MovementMode, 'x' | 'y' | 'z' | 'cycle_gt'>) => `${mode.x},${mode.y},${mode.z},${mode.cycle_gt}`;
const describeMode = (mode: Pick<MovementMode, 'x' | 'y' | 'z' | 'cycle_gt'>) => `${mode.x},${mode.y},${mode.z} / ${mode.cycle_gt} gt`;

/** What one engine got for one machine and stat, and whether it agrees with the stored value. */
function resultCell(machine: Machine, stat: StatInfo, model: EngineModel) {
  const result: EngineResult | undefined = machine.engine_results[model.label];
  const skipped = result?.errors.find(error => error.startsWith('Skipped:'));
  if (skipped) {
    const cell = el('td', 'result-cell muted', 'Skipped');
    cell.title = skipped;
    return cell;
  }
  const ok = machine.verified[stat.id]?.includes(model.label) ?? false;
  const cell = el('td', `result-cell ${ok ? 'verified' : 'failed'}`);
  const found = new Map((result?.modes ?? []).map(mode => [modeKey(mode), mode]));
  if (stat.id === 'movement_modes') {
    const modes = result?.modes ?? [];
    if (modes.length) for (const mode of modes) cell.append(el('div', 'mono small', describeMode(mode)));
    else cell.append(el('div', 'small', 'No movement'));
  } else {
    // One value per stored movement mode, in the same order as the machine page.
    const key = stat.id as 'minimal_push_limit' | 'pinhole_size';
    cell.append(el('div', 'mono small', machine.movement_modes.map(mode => {
      const value = found.get(modeKey(mode))?.[key];
      return value === undefined ? '–' : String(value);
    }).join(', ')));
  }
  if (!ok && stat.id === 'movement_modes' && result?.errors.length) {
    const errors = el('div', 'result-error small', result.errors[0]);
    errors.title = result.errors.join('\n');
    cell.append(errors);
  }
  cell.title = ok ? 'Matches the stored value' : 'Differs from the stored value';
  return cell;
}

/** Every catalog machine with, for each cross-engine stat, one column per selected engine. */
function resultsTable(catalog: Catalog, models: EngineModel[], machines: Machine[], machineLink: (text: string, id: number) => HTMLAnchorElement) {
  const wrap = el('div', 'model-results-scroll');
  const stats = catalog.stats.filter(stat => stat.engines.length > 1);
  if (!models.length) { wrap.append(el('p', 'muted', 'Add an engine to the comparison to see its results.')); return wrap; }
  const table = el('table', 'model-results');
  const top = el('tr'), sub = el('tr');
  for (const name of ['ID', 'Name']) { const th = el('th', '', name); th.rowSpan = 2; top.append(th); }
  for (const stat of stats) {
    const th = el('th', 'stat-head', stat.label); th.colSpan = models.length; top.append(th);
    for (const model of models) sub.append(el('th', 'engine-head', model.label));
  }
  const head = el('thead'); head.append(top, sub); table.append(head);
  const body = el('tbody');
  for (const machine of machines) {
    const tr = el('tr');
    tr.append(el('td', 'mono'), el('td'));
    tr.children[0].append(machineLink(String(machine.id), machine.id));
    tr.children[1].append(machineLink(machine.name, machine.id));
    for (const stat of stats) for (const model of models) tr.append(resultCell(machine, stat, model));
    body.append(tr);
  }
  table.append(body); wrap.append(table);
  return wrap;
}

/** Whether the engine reproduces the stored value of every cross-engine stat for the machine. */
const agrees = (catalog: Catalog, machine: Machine, model: EngineModel) =>
  catalog.stats.every(stat => stat.engines.length < 2 || (machine.verified[stat.id]?.includes(model.label) ?? false));

export function mountModels(
  root: HTMLElement,
  catalog: Catalog,
  machineLink: (text: string, id: number) => HTMLAnchorElement,
) {
  const models = catalog.models;
  const selected = new Set(models.map(model => model.id));
  const page = el('div', 'models-page');
  const hero = el('header', 'models-hero');
  hero.append(el('h1', '', 'Simulator engines'), el('p', 'muted', 'Every machine is simulated by the engines below. The upstream simulator produced the stored values; the others check them. Each engine has its own rules and limits.'));

  const engines = section('Engines', 'Open Details for what an engine can simulate. Add engines to the comparison below.');
  const cards = el('div', 'model-cards');
  const compareSection = section('Differences', 'Only what differs between the selected engines.');
  const resultsSection = section('Catalog results', 'What each selected engine found for every machine. Green matches the stored value, red does not; hover a red cell for the details.');
  const compareHost = el('div'), resultsHost = el('div');
  let disagreeOnly = false;
  const disagreeLabel = el('label', 'models-filter');
  const disagreeBox = el('input'); disagreeBox.type = 'checkbox'; disagreeBox.id = 'models-disagree-only';
  disagreeBox.addEventListener('change', () => { disagreeOnly = disagreeBox.checked; refresh(); });
  disagreeLabel.append(disagreeBox, ' Only machines where a selected engine disagrees');
  compareSection.append(compareHost); resultsSection.append(disagreeLabel, resultsHost);
  const chosen = () => models.filter(model => selected.has(model.id));
  const refresh = () => {
    compareHost.replaceChildren(comparison(chosen()));
    // The first model produced the stored values, so only the other selected engines can disagree.
    const checkers = chosen().filter(model => model !== models[0]);
    const lines = checkers.map(model => {
      const count = catalog.machines.filter(machine => agrees(catalog, machine, model)).length;
      return el('p', 'small', `${model.label}: agrees on ${count} of ${catalog.machines.length} machines for every stat`);
    });
    const machines = disagreeOnly
      ? catalog.machines.filter(machine => checkers.some(model => !agrees(catalog, machine, model)))
      : catalog.machines;
    resultsHost.replaceChildren(...lines, machines.length
      ? resultsTable(catalog, chosen(), machines, machineLink)
      : el('p', 'muted', 'No disagreements for the selected engines.'));
  };
  for (const model of models) {
    cards.append(modelCard(model, true, on => { if (on) selected.add(model.id); else selected.delete(model.id); refresh(); }));
  }
  engines.append(cards);
  page.append(hero, engines, compareSection, resultsSection);
  refresh();
  root.append(page);
}
