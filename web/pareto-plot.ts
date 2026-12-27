import type { Machine } from './types';

export interface ParetoPoint {
  x: number;
  y: number;
  machines: Machine[];
  frontier: boolean;
}

interface Axis {
  label: string;
  axisLabel?: string;
  fractional?: boolean;
}

interface Position { x: number; y: number }
interface Range { min: number; max: number; logarithmic: boolean }
interface Tick { value: number; label: string }
interface Marker { point: ParetoPoint; button: HTMLButtonElement }

const maxZoom = 64;
const fullView = { scale: 1, x: 0, y: 0 };
const center = { x: 0.5, y: 0.5 };

function range(points: ParetoPoint[], key: keyof Position): Range {
  let min = Infinity, max = -Infinity;
  for (const point of points) {
    min = Math.min(min, point[key]);
    max = Math.max(max, point[key]);
  }
  const logarithmic = min > 0 && max / min >= 50;
  const low = logarithmic ? Math.log10(min) : min;
  const high = logarithmic ? Math.log10(max) : max;
  const padding = (high - low) * 0.08 || Math.max(high * 0.08, 0.5);
  return { min: low - padding, max: high + padding, logarithmic };
}

function linearTicks(min: number, max: number, count: number, integer: boolean): Tick[] {
  const targetStep = (max - min) / count;
  const magnitude = 10 ** Math.floor(Math.log10(targetStep));
  const increment = [1, 2, 5, 10].find(value => value * magnitude >= targetStep)!;
  const step = Math.max(integer ? 1 : 0, increment * magnitude);
  const decimals = Math.max(0, Math.ceil(-Math.log10(step)));
  const result: Tick[] = [];
  for (let index = Math.max(0, Math.ceil(min / step)); index <= Math.floor(max / step); index++) {
    const value = index * step;
    result.push({ value, label: value.toFixed(decimals) });
  }
  return result;
}

function ticks(range: Range, min: number, max: number, count: number, integer: boolean): Tick[] {
  if (!range.logarithmic) return linearTicks(min, max, count, integer);
  if (max - min < 1) return linearTicks(10 ** min, 10 ** max, count, integer);
  const multiples = count / (max - min) >= 3 ? [1, 2, 5] : [1];
  const result: Tick[] = [];
  for (let exponent = Math.floor(min); exponent <= Math.floor(max); exponent++) {
    for (const multiple of multiples) {
      const value = multiple * 10 ** exponent;
      const position = Math.log10(value);
      if (position >= min && position <= max && (!integer || value >= 1)) {
        result.push({ value, label: value.toFixed(Math.max(0, -exponent)) });
      }
    }
  }
  return result;
}

function axisLabel(axis: Axis, range: Range) {
  return `${axis.axisLabel ?? axis.label}${range.logarithmic ? ' · log scale' : ''}`;
}

export function mountParetoPlot(
  chart: HTMLElement,
  toolbar: { zoomIn: HTMLButtonElement; zoomOut: HTMLButtonElement; reset: HTMLButtonElement },
  callbacks: {
    label: (point: ParetoPoint) => string;
    preview: (marker: Marker | null) => void;
    select: (point: ParetoPoint) => void;
  },
) {
  const canvas = chart.querySelector('canvas')!;
  const context = canvas.getContext('2d')!;
  const surface = chart.querySelector<HTMLElement>('.pareto-points')!;
  const styles = getComputedStyle(chart);
  const color = (name: string) => styles.getPropertyValue(name).trim();
  const theme = { grid: color('--border'), text: color('--muted'), axis: color('--text'), frontier: color('--primary') };
  let frame = 0, view = fullView;
  let axes: { horizontal: Axis; vertical: Axis; x: Range; y: Range } | undefined;
  let markers: Marker[] = [], frontier: ParetoPoint[] = [];
  let selected: HTMLButtonElement | undefined;

  function draw() {
    frame = 0;
    callbacks.preview(null);
    const width = canvas.clientWidth, height = canvas.clientHeight;
    if (!axes || !width || !height) return;
    const dpr = window.devicePixelRatio;
    const pixelWidth = Math.round(width * dpr), pixelHeight = Math.round(height * dpr);
    if (canvas.width !== pixelWidth || canvas.height !== pixelHeight) {
      canvas.width = pixelWidth;
      canvas.height = pixelHeight;
    }
    context.setTransform(dpr, 0, 0, dpr, 0, 0);
    context.clearRect(0, 0, width, height);

    const left = surface.offsetLeft, top = surface.offsetTop;
    const plotWidth = surface.clientWidth, plotHeight = surface.clientHeight;
    const right = left + plotWidth, bottom = top + plotHeight;
    const { x, y, horizontal, vertical } = axes;
    const dx = x.max - x.min, dy = y.max - y.min;
    const scaleX = (value: number) => plotWidth * (view.x + view.scale * ((x.logarithmic ? Math.log10(value) : value) - x.min) / dx);
    const scaleY = (value: number) => plotHeight * (view.y + view.scale * (y.max - (y.logarithmic ? Math.log10(value) : value)) / dy);
    const xMin = x.min - dx * view.x / view.scale, xMax = xMin + dx / view.scale;
    const yMax = y.max + dy * view.y / view.scale, yMin = yMax - dy / view.scale;

    context.lineWidth = 1;
    context.strokeStyle = theme.grid;
    context.fillStyle = theme.text;
    context.font = '12px ui-monospace, monospace';
    context.beginPath();
    context.textAlign = 'center';
    context.textBaseline = 'top';
    for (const tick of ticks(x, xMin, xMax, Math.max(2, Math.floor(plotWidth / 76)), !horizontal.fractional)) {
      const px = left + scaleX(tick.value);
      context.moveTo(px, top);
      context.lineTo(px, bottom + 4);
      context.fillText(tick.label, px, bottom + 9);
    }
    context.textAlign = 'right';
    context.textBaseline = 'middle';
    for (const tick of ticks(y, yMin, yMax, Math.max(2, Math.floor(plotHeight / 45)), !vertical.fractional)) {
      const py = top + scaleY(tick.value);
      context.moveTo(left - 4, py);
      context.lineTo(right, py);
      context.fillText(tick.label, left - 8, py, left - 26);
    }
    context.stroke();
    context.strokeRect(left, top, plotWidth, plotHeight);

    context.fillStyle = theme.axis;
    context.font = `13px ${styles.fontFamily}`;
    context.textAlign = 'center';
    context.fillText(axisLabel(horizontal, x), left + plotWidth / 2, bottom + 36);
    context.save();
    context.translate(13, top + plotHeight / 2);
    context.rotate(-Math.PI / 2);
    context.fillText(axisLabel(vertical, y), 0, 0);
    context.restore();

    context.save();
    context.translate(left, top);
    context.beginPath();
    context.rect(0, 0, plotWidth, plotHeight);
    context.clip();
    context.beginPath();
    let previous: ParetoPoint | undefined;
    for (const point of frontier) {
      const px = scaleX(point.x), py = scaleY(point.y);
      if (previous) {
        context.lineTo(px, scaleY(previous.y));
        context.lineTo(px, py);
      } else context.moveTo(px, py);
      previous = point;
    }
    context.strokeStyle = theme.frontier;
    context.lineWidth = 1.5;
    context.stroke();
    context.restore();

    for (const { point, button } of markers) {
      const px = scaleX(point.x), py = scaleY(point.y);
      button.hidden = px < 0 || px > plotWidth || py < 0 || py > plotHeight;
      if (!button.hidden) button.style.transform = `translate(${px}px, ${py}px) translate(-50%, -50%)`;
    }
  }

  function requestDraw() {
    if (!frame) frame = requestAnimationFrame(draw);
  }

  function setView(scale: number, x: number, y: number) {
    const limit = 1 - scale;
    view = { scale, x: Math.max(limit, Math.min(0, x)), y: Math.max(limit, Math.min(0, y)) };
    toolbar.zoomOut.disabled = !axes || scale <= 1;
    toolbar.zoomIn.disabled = !axes || scale >= maxZoom;
    toolbar.reset.disabled = !axes || scale <= 1;
    requestDraw();
  }

  function zoom(factor: number, anchor: Position, destination = anchor) {
    const scale = Math.max(1, Math.min(maxZoom, view.scale * factor));
    const ratio = scale / view.scale;
    setView(scale, destination.x - (anchor.x - view.x) * ratio, destination.y - (anchor.y - view.y) * ratio);
  }

  function localPosition(point: Position) {
    const bounds = surface.getBoundingClientRect();
    return { x: (point.x - bounds.left) / bounds.width, y: (point.y - bounds.top) / bounds.height };
  }

  toolbar.zoomOut.addEventListener('click', () => zoom(1 / 1.5, center));
  toolbar.zoomIn.addEventListener('click', () => zoom(1.5, center));
  toolbar.reset.addEventListener('click', () => setView(1, 0, 0));
  chart.addEventListener('wheel', event => {
    if (!event.deltaY) return;
    event.preventDefault();
    if (view.scale === 1 && event.deltaY > 0) return;
    const units = event.deltaMode === WheelEvent.DOM_DELTA_LINE ? 16
      : event.deltaMode === WheelEvent.DOM_DELTA_PAGE ? surface.clientHeight : 1;
    zoom(Math.exp(-event.deltaY * units * 0.002), localPosition({ x: event.clientX, y: event.clientY }));
  }, { passive: false });
  surface.addEventListener('keydown', event => {
    if (event.target !== surface) return;
    const { scale, x, y } = view;
    switch (event.key) {
      case '+': case '=': zoom(1.5, center); break;
      case '-': zoom(1 / 1.5, center); break;
      case '0': setView(1, 0, 0); break;
      case 'ArrowLeft': setView(scale, x + 0.1, y); break;
      case 'ArrowRight': setView(scale, x - 0.1, y); break;
      case 'ArrowUp': setView(scale, x, y + 0.1); break;
      case 'ArrowDown': setView(scale, x, y - 0.1); break;
      default: return;
    }
    event.preventDefault();
  });

  const pointers = new Map<number, Position>();
  let dragged = false;
  surface.addEventListener('pointerdown', event => {
    if (event.button !== 0 || pointers.size >= 2) return;
    if (!pointers.size) dragged = false;
    pointers.set(event.pointerId, { x: event.clientX, y: event.clientY });
    // Capture on the original target so a tap can still activate a point.
    (event.target as HTMLElement).setPointerCapture(event.pointerId);
  });
  surface.addEventListener('pointermove', event => {
    const previous = pointers.get(event.pointerId);
    if (!previous) return;
    const next = { x: event.clientX, y: event.clientY };
    const dx = next.x - previous.x, dy = next.y - previous.y;
    const other = [...pointers].find(([id]) => id !== event.pointerId)?.[1];
    if (!dragged && !other && Math.hypot(dx, dy) < 4) return;
    pointers.set(event.pointerId, next);
    if (!dragged) {
      dragged = true;
      surface.dataset.dragging = '';
      callbacks.preview(null);
    }
    if (other) {
      const midpoint = (point: Position) => localPosition({ x: (point.x + other.x) / 2, y: (point.y + other.y) / 2 });
      const span = (point: Position) => Math.hypot(point.x - other.x, point.y - other.y);
      zoom(span(next) / Math.max(1, span(previous)), midpoint(previous), midpoint(next));
    } else {
      setView(view.scale, view.x + dx / surface.clientWidth, view.y + dy / surface.clientHeight);
    }
  });
  const endPointer = (event: PointerEvent) => {
    pointers.delete(event.pointerId);
    if (!pointers.size) delete surface.dataset.dragging;
  };
  surface.addEventListener('pointerup', endPointer);
  surface.addEventListener('pointercancel', endPointer);
  surface.addEventListener('lostpointercapture', endPointer);
  surface.addEventListener('click', event => {
    if (dragged && event.detail) event.stopPropagation();
  }, { capture: true });

  const observer = new ResizeObserver(requestDraw);
  observer.observe(chart);
  return {
    update(points: ParetoPoint[], horizontal: Axis, vertical: Axis) {
      axes = points.length ? { horizontal, vertical, x: range(points, 'x'), y: range(points, 'y') } : undefined;
      frontier = points.filter(point => point.frontier);
      selected = undefined;
      markers = points.map(point => {
        const button = document.createElement('button');
        button.type = 'button';
        button.className = point.frontier ? 'pareto-point pareto-frontier-point' : 'pareto-point';
        button.setAttribute('aria-label', callbacks.label(point));
        button.setAttribute('aria-controls', 'pareto-selection');
        button.setAttribute('aria-pressed', 'false');
        if (point.machines.length > 1) button.textContent = String(point.machines.length);
        const marker = { point, button };
        const preview = () => { if (!pointers.size) callbacks.preview(marker); };
        const clearPreview = () => callbacks.preview(null);
        button.addEventListener('pointerenter', event => { if (event.pointerType !== 'touch') preview(); });
        button.addEventListener('pointerleave', clearPreview);
        button.addEventListener('focus', preview);
        button.addEventListener('blur', clearPreview);
        button.addEventListener('click', () => {
          selected?.setAttribute('aria-pressed', 'false');
          selected = button;
          button.setAttribute('aria-pressed', 'true');
          callbacks.select(point);
        });
        return marker;
      });
      surface.replaceChildren(...markers.map(marker => marker.button));
      setView(1, 0, 0);
    },
    dispose() {
      observer.disconnect();
      cancelAnimationFrame(frame);
    },
  };
}
