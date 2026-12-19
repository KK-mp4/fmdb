import type { Catalog, EngineModel, Machine, McjeRelease, VersionCheck } from './types';
import './version-timeline.css';

const labels = {
  matched: 'Movement matched',
  different: 'Movement differed',
  failed: 'No moving cycle found',
  untested: 'No conclusive check',
};

type Outcome = keyof typeof labels;
type Measurement = { engine: EngineModel; check?: VersionCheck };
type Cycle = { x: number; y: number; z: number; cycle_gt: number | string };
const cycleKey = ({ x, y, z, cycle_gt }: Cycle) => `${x},${y},${z}/${cycle_gt}`;
const describeCycle = ({ x, y, z, cycle_gt }: Cycle) => `(${x}, ${y}, ${z}) in ${cycle_gt} gt`;
const dateFormat = new Intl.DateTimeFormat('en', { dateStyle: 'long', timeZone: 'UTC' });

export function releaseOutcome(checks: VersionCheck[], modes: Cycle[]): Outcome {
  const expected = new Set(modes.map(cycleKey));
  const completed = checks.filter(check => check.status === 'completed');
  const successful = completed.filter(check => check.modes.length > 0);
  const observedMotion = checks.some(check => check.modes.length > 0);
  const unexpected = checks.some(check => check.modes.some(mode => !expected.has(cycleKey(mode))));
  if (unexpected || (observedMotion && successful.length < completed.length)) return 'different';
  if (successful.some(check => new Set(check.modes.map(cycleKey)).size !== expected.size)) return 'different';
  if (successful.length) return 'matched';
  return completed.length ? 'failed' : 'untested';
}

function node<K extends keyof HTMLElementTagNameMap>(tag: K, text?: string) {
  const result = document.createElement(tag);
  if (text) result.textContent = text;
  return result;
}

function measurementDetails({ engine, check }: Measurement, modes: Cycle[], eligible: boolean) {
  const item = node('li');
  item.append(node('strong', engine.label));
  if (!check) {
    item.append(node('p', eligible ? 'Check not recorded' : 'Earlier than the assumed minimum'));
    return item;
  }
  const state = {
    completed: labels[releaseOutcome([check], modes)],
    inconclusive: 'Inconclusive',
    unsupported: 'Build exceeds simulator capabilities',
    unavailable: 'Simulator unavailable',
  }[check.status];
  item.append(node('p', state));
  if (check.modes.length) item.append(node('p', `Measured ${check.modes.map(describeCycle).join(', ')}`));
  if (check.status === 'completed') {
    const found = new Set(check.modes.map(cycleKey));
    const missing = modes.filter(mode => !found.has(cycleKey(mode)));
    if (missing.length) item.append(node('p', `Missing ${missing.map(describeCycle).join(', ')}`));
  }
  for (const error of check.errors) item.append(node('p', error));
  return item;
}

export function versionTimeline(machine: Machine, catalog: Catalog) {
  const section = node('section');
  section.className = 'version-timeline';
  section.setAttribute('aria-label', 'Minecraft Java Edition compatibility');
  const heading = node('h2', 'Minecraft Java Edition');
  heading.className = 'eyebrow';
  const releases = catalog.mcje_versions ?? [];
  const minimum = releases.find(release => release.id === machine.assumed_min_mcje_version_id);
  const latest = releases.at(-1);
  const summary = node('p', minimum ? `Assumed support from ${minimum.name}` : 'Assumed minimum unknown');
  summary.className = 'small';
  section.append(heading, summary);
  if (!latest) return section;

  const track = node('div');
  track.className = 'version-track';
  const width = Math.max(1, latest.release_order - releases[0].release_order);
  const position = (release: McjeRelease) => (release.release_order - releases[0].release_order) / width;
  track.style.setProperty('--releases', String(width));
  track.style.setProperty('--minimum', `${minimum ? position(minimum) * 100 : 100}%`);
  const scale = node('div');
  scale.className = 'version-scale';
  scale.setAttribute('aria-hidden', 'true');
  track.append(scale);
  const details = node('div');
  details.className = 'version-details';
  details.id = `version-details-${machine.id}`;
  details.hidden = true;
  let pinned: string | undefined;
  const buttons = new Map<string, HTMLButtonElement>();
  const renderDetails = new Map<string, () => void>();

  const byVersion = new Map<string, Measurement[]>();
  for (const engine of catalog.models) {
    const items = byVersion.get(engine.game_version_id) ?? [];
    items.push({ engine, check: machine.version_checks?.engines[engine.id] });
    byVersion.set(engine.game_version_id, items);
  }
  const lanes: number[] = [];
  for (const release of releases) {
    const measurements = byVersion.get(release.id) ?? [];
    if (!measurements.length && release !== minimum && release !== latest) continue;
    const eligible = !!minimum && release.release_order >= minimum.release_order;
    const checks = measurements.flatMap(({ check }) => check ? [check] : []);
    const outcome = releaseOutcome(checks, machine.movement_modes);
    const marker = node('button');
    marker.type = 'button';
    marker.className = `version-marker ${outcome}`;
    marker.dataset.version = release.id;
    marker.setAttribute('aria-label', `${release.name}, ${labels[outcome]}`);
    marker.setAttribute('aria-controls', details.id);
    marker.setAttribute('aria-expanded', 'false');
    const x = position(release);
    const availableLane = lanes.findIndex(previous => x - previous >= 0.12);
    const lane = availableLane === -1 ? lanes.length : availableLane;
    lanes[lane] = x;
    marker.style.setProperty('--position', `${x * 100}%`);
    marker.style.setProperty('--lane', String(lane));
    marker.append(node('span', { matched: '✓', different: '!', failed: '×', untested: '–' }[outcome]));
    buttons.set(release.id, marker);
    track.append(marker);
    renderDetails.set(release.id, () => {
      const date = node('time', dateFormat.format(new Date(`${release.release_date}T00:00:00Z`)));
      date.dateTime = release.release_date;
      const title = node('p');
      title.append(node('strong', release.name), ' · ', date);
      details.replaceChildren(title, node('p', labels[outcome]));
      if (!measurements.length) details.append(node('p', 'No bundled simulator targets this release.'));
      else {
        const completed = checks.filter(check => check.status === 'completed').length;
        const budget = machine.version_checks?.max_ticks;
        details.append(node('p', `${completed} of ${measurements.length} checks completed${budget && checks.length ? ` · ${budget} gt per trial` : ''}`));
        const list = node('ul');
        list.append(...measurements.map(item => measurementDetails(item, machine.movement_modes, eligible)));
        details.append(list);
      }
    });
    marker.addEventListener('pointerenter', event => { if (event.pointerType === 'mouse') show(release.id); });
    marker.addEventListener('pointerleave', () => show(marker === document.activeElement ? release.id : pinned));
    marker.addEventListener('focus', () => show(release.id));
    marker.addEventListener('blur', () => show(pinned));
    marker.addEventListener('click', () => {
      pinned = pinned === release.id ? undefined : release.id;
      show(pinned);
    });
    marker.addEventListener('keydown', event => {
      if (event.key === 'Escape') { pinned = undefined; show(undefined); }
    });
  }
  function show(id: string | undefined) {
    for (const [key, marker] of buttons) marker.setAttribute('aria-expanded', String(key === id));
    details.hidden = !id;
    if (id) renderDetails.get(id)?.();
  }
  track.style.setProperty('--lanes', String(lanes.length));
  const axis = node('div');
  axis.className = 'version-axis muted small';
  axis.append(node('span', releases[0].name), node('span', latest.name));
  section.append(track, axis, details);
  return section;
}
