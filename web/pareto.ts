import { fastestSpeed, smallestPinhole, volume } from './metrics';
import { mountParetoPlot, type ParetoPoint } from './pareto-plot';
import type { Machine, MovementMode } from './types';

const maxCycleGt = 2048;
const previewLimit = 3;
const selectionBatchSize = 6;
const withinCycleLimit = (mode: MovementMode) => Number(mode.cycle_gt) <= maxCycleGt;

interface Metric {
  label: string;
  axisLabel?: string;
  maximize?: boolean;
  fractional?: boolean;
  value: (machine: Machine) => number | null;
}

const metrics = {
  blocks: { label: 'Block count', value: machine => machine.block_count },
  volume: { label: 'Volume', axisLabel: 'Volume (blocks³)', value: volume },
  pinhole: { label: 'Pinhole size', axisLabel: 'Pinhole size (blocks)', value: smallestPinhole },
  speed: { label: 'Speed (blocks/s)', value: machine => fastestSpeed(machine.movement_modes.filter(withinCycleLimit)), maximize: true, fractional: true },
  push: { label: 'Minimal push limit', value: machine => machine.minimal_push_limit ?? null },
} satisfies Record<string, Metric>;

type MetricId = keyof typeof metrics;
const formatValue = new Intl.NumberFormat('en', { maximumFractionDigits: 3 }).format;

function plotPoints(machines: Machine[], horizontal: Metric, vertical: Metric) {
  const groups = new Map<string, ParetoPoint>();
  for (const machine of machines) {
    const x = horizontal.value(machine), y = vertical.value(machine);
    if (x == null || y == null || !Number.isFinite(x) || !Number.isFinite(y)) continue;
    const key = `${x},${y}`;
    const group = groups.get(key);
    if (group) group.machines.push(machine);
    else groups.set(key, { x, y, machines: [machine], frontier: false });
  }

  const xOrder = horizontal.maximize ? -1 : 1;
  const yOrder = vertical.maximize ? -1 : 1;
  const points = [...groups.values()].sort((a, b) => xOrder * (a.x - b.x) || yOrder * (a.y - b.y));
  // Best x comes first, with best y first at each x. An equal y is already dominated.
  let bestY = Infinity;
  for (const point of points) {
    const y = yOrder * point.y;
    if (y < bestY) {
      point.frontier = true;
      bestY = y;
    }
  }
  return points;
}

function axisSelect(select: HTMLSelectElement, initial: MetricId) {
  for (const [id, metric] of Object.entries(metrics)) select.add(new Option(metric.label, id));
  select.value = initial;
  return select;
}

export function mountPareto(
  root: HTMLElement,
  machines: Machine[],
  machineCard: (machine: Machine) => HTMLElement,
  filterLink?: HTMLAnchorElement,
) {
  const eligibleMachines = machines.filter(machine =>
    !machine.movement_modes.length || machine.movement_modes.some(withinCycleLimit),
  );
  const overLimit = machines.length - eligibleMachines.length;
  const section = document.createElement('section');
  section.className = 'pareto-layout';
  section.innerHTML = `
    <div class="pareto-sidebar">
      <div class="pareto-controls">
        <header>
          <h1>Pareto frontier</h1>
          <p class="muted small">Higher speed and lower values for the other metrics are better.</p>
        </header>
        <div class="pareto-axes">
          <label class="select-label">Horizontal axis<select id="pareto-x"></select></label>
          <label class="select-label">Vertical axis<select id="pareto-y"></select></label>
        </div>
        <div class="pareto-tools" role="group" aria-label="Chart zoom">
          <button type="button" id="pareto-zoom-out" aria-label="Zoom out">−</button>
          <button type="button" id="pareto-zoom-in" aria-label="Zoom in">+</button>
          <button type="button" id="pareto-reset">Reset view</button>
        </div>
        <div class="pareto-caption small">
          <div class="pareto-legend">
            <span><i class="pareto-key" aria-hidden="true"></i>Machine</span>
            <span><i class="pareto-key pareto-key-frontier" aria-hidden="true"></i>On the frontier</span>
          </div>
          <p id="pareto-count" class="muted" role="status"></p>
        </div>
      </div>
      <div class="pareto-readout small">
        <p class="muted" id="pareto-help">Scroll or pinch to zoom. Drag to pan. Select a point to browse its machines.</p>
        <div id="pareto-selection" hidden>
          <p role="status"></p>
          <div class="pareto-cards"></div>
          <button type="button" hidden></button>
        </div>
      </div>
    </div>
    <div class="pareto-stage">
      <div class="pareto-chart">
        <canvas aria-hidden="true"></canvas>
        <div class="pareto-points" tabindex="0" role="group" aria-label="Machine scatterplot" aria-describedby="pareto-help"></div>
        <div id="pareto-preview" class="small" inert hidden>
          <p></p>
          <div class="pareto-cards"></div>
          <p class="muted"></p>
        </div>
      </div>
      <p class="empty muted" id="pareto-empty" hidden>No machines have values for both selected metrics.</p>
    </div>`;
  root.append(section);
  const footer = document.querySelector<HTMLElement>('.site-footer')!;
  section.querySelector('.pareto-sidebar')!.append(footer);

  let xId: MetricId = 'speed', yId: MetricId = 'blocks';
  const xSelect = axisSelect(section.querySelector<HTMLSelectElement>('#pareto-x')!, xId);
  const ySelect = axisSelect(section.querySelector<HTMLSelectElement>('#pareto-y')!, yId);
  const chart = section.querySelector<HTMLElement>('.pareto-chart')!;
  const help = section.querySelector<HTMLElement>('#pareto-help')!;
  const preview = section.querySelector<HTMLElement>('#pareto-preview')!;
  const previewCards = preview.querySelector('.pareto-cards')!;
  const previewStatus = preview.querySelector('p')!;
  const previewMore = preview.querySelector<HTMLElement>('.muted')!;
  const selection = section.querySelector<HTMLElement>('#pareto-selection')!;
  const selectionStatus = selection.querySelector('p')!;
  const selectionCards = selection.querySelector('.pareto-cards')!;
  const showMore = selection.querySelector('button')!;
  const total = section.querySelector<HTMLElement>('#pareto-count')!;
  const empty = section.querySelector<HTMLElement>('#pareto-empty')!;
  if (filterLink) {
    const note = document.createElement('p');
    note.append(filterLink);
    section.querySelector('.pareto-sidebar header')!.append(note);
    if (!machines.length) empty.textContent = 'No machines match the catalog filter.';
  }
  const toolbar = {
    zoomOut: section.querySelector<HTMLButtonElement>('#pareto-zoom-out')!,
    zoomIn: section.querySelector<HTMLButtonElement>('#pareto-zoom-in')!,
    reset: section.querySelector<HTMLButtonElement>('#pareto-reset')!,
  };

  function values(point: ParetoPoint) {
    return `${metrics[xId].label} ${formatValue(point.x)} · ${metrics[yId].label} ${formatValue(point.y)}${point.frontier ? ' · On the frontier' : ''}`;
  }

  function summary(point: ParetoPoint) {
    const count = point.machines.length;
    return count === 1 ? values(point) : `${count} machines at this point · ${values(point)}`;
  }

  function showPreview(point: ParetoPoint, button: HTMLButtonElement) {
    preview.hidden = false;
    previewStatus.textContent = summary(point);
    previewCards.replaceChildren(...point.machines.slice(0, previewLimit).map(machineCard));
    previewMore.hidden = point.machines.length <= previewLimit;

    const bounds = chart.getBoundingClientRect();
    const anchor = button.getBoundingClientRect();
    const left = anchor.left - preview.offsetWidth - 8;
    const right = anchor.right + 8;
    const maxLeft = bounds.right - preview.offsetWidth - 8;
    const fitsBeside = left >= bounds.left + 8 || right <= maxLeft;
    const minTop = Math.max(bounds.top, 0) + 8;
    const bottom = Math.min(bounds.bottom, window.innerHeight) - 8;
    const above = anchor.top - minTop - 8, below = bottom - anchor.bottom - 8;
    // On narrow charts, fit the cards above or below the point.
    const available = fitsBeside ? bottom - minTop : Math.max(above, below);
    while (preview.offsetHeight > available && previewCards.childElementCount > 1) {
      previewCards.lastElementChild!.remove();
      previewMore.hidden = false;
    }
    const remaining = point.machines.length - previewCards.childElementCount;
    previewMore.textContent = `+${remaining} more · Select to view all`;

    const height = preview.offsetHeight;
    const top = fitsBeside ? anchor.top + (anchor.height - height) / 2
      : above >= below ? anchor.top - height - 8 : anchor.bottom + 8;
    const x = left >= bounds.left + 8 ? left : Math.min(right, maxLeft);
    preview.style.left = `${x - bounds.left}px`;
    preview.style.top = `${Math.max(minTop, Math.min(top, bottom - height)) - bounds.top}px`;
  }

  const plot = mountParetoPlot(chart, toolbar, {
    label(point) {
      if (point.machines.length > previewLimit) return summary(point);
      return `${point.machines.map(machine => machine.name).join(', ')} · ${values(point)}`;
    },
    preview(marker) {
      if (marker) showPreview(marker.point, marker.button);
      else preview.hidden = true;
    },
    select(point) {
      preview.hidden = true;
      help.hidden = true;
      selection.hidden = false;
      selectionStatus.textContent = summary(point);
      selectionCards.replaceChildren();
      function appendBatch() {
        const start = selectionCards.childElementCount;
        selectionCards.append(...point.machines.slice(start, start + selectionBatchSize).map(machineCard));
        const remaining = point.machines.length - selectionCards.childElementCount;
        showMore.hidden = !remaining;
        showMore.textContent = `Show more (${remaining} remaining)`;
      }
      showMore.onclick = appendBatch;
      appendBatch();
      selectionCards.firstElementChild!.scrollIntoView({ block: 'nearest' });
    },
  });

  function update() {
    xId = xSelect.value as MetricId;
    yId = ySelect.value as MetricId;
    const horizontal: Metric = metrics[xId], vertical: Metric = metrics[yId];
    const points = plotPoints(eligibleMachines, horizontal, vertical);
    let plotted = 0, frontier = 0;
    for (const point of points) {
      plotted += point.machines.length;
      if (point.frontier) frontier += point.machines.length;
    }
    const missing = eligibleMachines.length - plotted;
    const counts = [`${plotted} plotted`, `${frontier} on the frontier`];
    if (missing) counts.push(`${missing} missing data`);
    if (overLimit) counts.push(`${overLimit} over ${formatValue(maxCycleGt)} gt/cycle`);
    total.textContent = counts.join(' · ');
    chart.hidden = !points.length;
    empty.hidden = !!points.length;
    selection.hidden = preview.hidden = true;
    selectionCards.replaceChildren();
    showMore.onclick = null;
    help.hidden = !points.length;
    plot.update(points, horizontal, vertical);
  }

  xSelect.addEventListener('change', () => {
    if (xSelect.value === ySelect.value) ySelect.value = xId;
    update();
  });
  ySelect.addEventListener('change', () => {
    if (xSelect.value === ySelect.value) xSelect.value = yId;
    update();
  });
  update();
  return () => {
    plot.dispose();
    root.after(footer);
  };
}
