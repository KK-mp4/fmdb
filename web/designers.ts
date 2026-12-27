import { hierarchy, pack } from 'd3-hierarchy';
import { select } from 'd3-selection';
import { zoom, zoomIdentity, zoomTransform } from 'd3-zoom';
import { machineTrophies } from './trophies';
import type { Designer, Machine } from './types';

export interface DesignerProfile { designer: Designer; contributions: Machine[] }

// A superellipse (exponent 4), shared by every avatar regardless of its size.
const squircle = `polygon(${Array.from({ length: 128 }, (_, index) => {
  const angle = index * Math.PI / 64;
  const coordinate = (value: number) => 50 + 50 * Math.sign(value) * Math.sqrt(Math.abs(value));
  return `${coordinate(Math.cos(angle))}% ${coordinate(Math.sin(angle))}%`;
}).join(',')})`;

export function mountDesigners(
  root: HTMLElement,
  profiles: DesignerProfile[],
  name: (designer: Designer) => string,
  link: (text: string, designer: Designer, className: string) => HTMLAnchorElement,
  avatar: (designer: Designer, size: number) => HTMLImageElement,
  filterLink?: HTMLAnchorElement,
) {
  document.body.classList.add('designers-page');
  const section = document.createElement('section');
  section.className = 'designer-chart';
  section.setAttribute('aria-labelledby', 'designer-chart-title');
  section.innerHTML = `
    <header class="designer-chart-heading">
      <h1 id="designer-chart-title">Designers</h1>
      <p class="muted small">The people behind the flying machines. Bubble area shows machines contributed.</p>
    </header>
    <div class="designer-chart-surface" tabindex="0" role="group" aria-label="Designer bubbles" aria-describedby="designer-chart-help">
      <div class="designer-chart-bubbles"></div>
    </div>
    <p class="designer-chart-empty muted" hidden>No credited designers in the archive yet.</p>
    <p class="designer-chart-help muted small" id="designer-chart-help">Scroll or pinch to zoom · Drag to pan · Select a face to explore</p>
    <div class="designer-chart-tools" role="group" aria-label="Chart zoom">
      <button type="button" aria-label="Zoom out">−</button>
      <button type="button" aria-label="Zoom in">+</button>
      <button type="button" class="designer-chart-reset">Fit all</button>
    </div>
    <div class="designer-chart-tooltip" role="tooltip" id="designer-chart-tooltip" hidden></div>`;
  root.append(section);

  const surface = section.querySelector<HTMLDivElement>('.designer-chart-surface')!;
  const bubbles = section.querySelector<HTMLDivElement>('.designer-chart-bubbles')!;
  const tooltip = section.querySelector<HTMLDivElement>('.designer-chart-tooltip')!;
  const heading = section.querySelector<HTMLElement>('.designer-chart-heading')!;
  if (filterLink) heading.append(filterLink);
  const help = section.querySelector<HTMLElement>('.designer-chart-help')!;
  const tools = section.querySelector<HTMLElement>('.designer-chart-tools')!;
  const footer = document.querySelector<HTMLElement>('.site-footer')!;
  const [zoomOut, zoomIn, reset] = Array.from(section.querySelectorAll<HTMLButtonElement>('.designer-chart-tools button'));
  const entries = profiles.filter(profile => profile.contributions.length).sort((a, b) =>
    b.contributions.length - a.contributions.length || name(a.designer).localeCompare(name(b.designer)) || a.designer.id - b.designer.id);
  const empty = section.querySelector<HTMLElement>('.designer-chart-empty')!;
  empty.hidden = !!entries.length;
  if (filterLink) empty.textContent = 'No credited designers match the catalog filter.';

  const hideTooltip = () => { tooltip.hidden = true; };
  const selection = select(surface);
  const behavior = zoom<HTMLDivElement, unknown>()
    .scaleExtent([0.5, 16])
    .clickDistance(5)
    .on('start', () => { surface.classList.add('is-panning'); hideTooltip(); })
    .on('zoom', event => {
      bubbles.style.transform = `translate(${event.transform.x}px, ${event.transform.y}px) scale(${event.transform.k})`;
      zoomOut.disabled = event.transform.k <= 0.5;
      zoomIn.disabled = event.transform.k >= 16;
      hideTooltip();
    })
    .on('end', () => surface.classList.remove('is-panning'));
  selection.call(behavior).on('dblclick.zoom', null);
  const scaleBy = (factor: number) => selection.call(behavior.scaleBy, factor);
  zoomOut.addEventListener('click', () => scaleBy(1 / 1.5));
  zoomIn.addEventListener('click', () => scaleBy(1.5));
  reset.addEventListener('click', () => selection.call(behavior.transform, zoomIdentity));
  surface.addEventListener('keydown', event => {
    if (event.target !== surface) return;
    switch (event.key) {
      case '+': case '=': scaleBy(1.5); break;
      case '-': scaleBy(1 / 1.5); break;
      case '0': selection.call(behavior.transform, zoomIdentity); break;
      case 'ArrowLeft': selection.call(behavior.translateBy, 40 / zoomTransform(surface).k, 0); break;
      case 'ArrowRight': selection.call(behavior.translateBy, -40 / zoomTransform(surface).k, 0); break;
      case 'ArrowUp': selection.call(behavior.translateBy, 0, 40 / zoomTransform(surface).k); break;
      case 'ArrowDown': selection.call(behavior.translateBy, 0, -40 / zoomTransform(surface).k); break;
      default: return;
    }
    event.preventDefault();
  });

  function showTooltip(anchor: HTMLAnchorElement, designer: Designer, summary: string) {
    if (surface.classList.contains('is-panning')) return;
    tooltip.replaceChildren();
    const title = document.createElement('strong');
    title.textContent = name(designer);
    const detail = document.createElement('span');
    // Show the Minecraft username too when the public display name differs.
    const username = designer.mc_name?.trim();
    detail.textContent = `${username && username !== title.textContent ? `${username} · ` : ''}${summary}`;
    tooltip.append(title, detail);
    tooltip.hidden = false;
    anchor.setAttribute('aria-describedby', tooltip.id);
    const bounds = anchor.getBoundingClientRect(), chart = section.getBoundingClientRect();
    const x = bounds.left + bounds.width / 2 - chart.left - tooltip.offsetWidth / 2;
    const above = bounds.top - chart.top - tooltip.offsetHeight - 12;
    const y = above >= 8 ? above : bounds.bottom - chart.top + 12;
    tooltip.style.left = `${Math.max(8, Math.min(chart.width - tooltip.offsetWidth - 8, x))}px`;
    const minTop = heading.offsetTop - 8;
    const maxTop = footer.getBoundingClientRect().top - chart.top - tooltip.offsetHeight - 8;
    tooltip.style.top = `${Math.max(minTop, Math.min(maxTop, y))}px`;
  }

  const tree = hierarchy<{ profile?: DesignerProfile; children?: { profile: DesignerProfile }[] }>({
    children: entries.map(profile => ({ profile })),
  }).sum(datum => datum.profile?.contributions.length ?? 0);
  // Each squircle fits inside its packing circle. All sides scale with sqrt(count),
  // so avatar areas are proportional to counts and their footprints cannot overlap.
  const points = entries.length ? pack<typeof tree.data>().radius(node => Math.sqrt(node.value ?? 0)).padding(0.18)(tree).leaves() : [];
  const markers = points.map(point => {
    const { designer, contributions } = point.data.profile!;
    const anchor = link('', designer, 'designer-bubble');
    const count = contributions.length;
    const trophies = contributions.reduce((total, machine) => total + (machineTrophies.get(machine.id)?.length ?? 0), 0);
    const awards = trophies ? `${trophies} ${trophies === 1 ? 'trophy' : 'trophies'} · ` : '';
    const summary = `${awards}${count} ${count === 1 ? 'machine' : 'machines'}`;
    anchor.setAttribute('aria-label', `${name(designer)} · ${summary}`);
    const image = avatar(designer, 16);
    image.draggable = false;
    image.style.clipPath = squircle;
    // The default face also covers an unavailable or invalid custom avatar.
    image.addEventListener('error', () => { image.src = avatar({ ...designer, avatar_url: null }, 16).src; }, { once: true });
    anchor.append(image);
    if (trophies) {
      const icon = document.createElement('span');
      icon.className = 'trophy-icon';
      icon.setAttribute('aria-hidden', 'true');
      anchor.append(icon);
    }
    anchor.addEventListener('dragstart', event => event.preventDefault());
    anchor.addEventListener('pointerenter', event => { if (event.pointerType !== 'touch') showTooltip(anchor, designer, summary); });
    anchor.addEventListener('pointerleave', () => { hideTooltip(); anchor.removeAttribute('aria-describedby'); });
    anchor.addEventListener('focus', () => {
      // Bring keyboard-focused bubbles back into view after a pan.
      const bounds = anchor.getBoundingClientRect(), viewport = surface.getBoundingClientRect();
      if (bounds.left < viewport.left || bounds.right > viewport.right || bounds.top < viewport.top || bounds.bottom > viewport.bottom) {
        selection.call(behavior.transform, zoomIdentity);
      }
      showTooltip(anchor, designer, summary);
    });
    anchor.addEventListener('blur', hideTooltip);
    bubbles.append(anchor);
    return { point, anchor, side: point.r * Math.SQRT2 };
  });

  function layout() {
    section.style.setProperty('--designer-footer-height', `${footer.getBoundingClientRect().height}px`);
    if (!markers.length || !surface.clientWidth || !surface.clientHeight) return;
    const minX = Math.min(...markers.map(({ point, side }) => point.x - side / 2));
    const minY = Math.min(...markers.map(({ point, side }) => point.y - side / 2));
    const width = Math.max(...markers.map(({ point, side }) => point.x + side / 2)) - minX;
    const height = Math.max(...markers.map(({ point, side }) => point.y + side / 2)) - minY;
    // Fit the initial view between the overlays, while allowing zoomed/panned
    // bubbles to travel across the full viewport behind their blurred glass.
    const safeTop = heading.offsetTop + heading.offsetHeight + 16;
    const safeBottom = Math.min(help.offsetTop, tools.offsetTop) - 16;
    const availableHeight = Math.max(32, safeBottom - safeTop);
    const scale = Math.min(Math.max(32, surface.clientWidth - 32) / width, availableHeight / height);
    const left = (surface.clientWidth - width * scale) / 2, top = safeTop + (availableHeight - height * scale) / 2;
    for (const { point, anchor, side } of markers) {
      anchor.style.width = anchor.style.height = `${side * scale}px`;
      anchor.style.left = `${left + (point.x - minX - side / 2) * scale}px`;
      anchor.style.top = `${top + (point.y - minY - side / 2) * scale}px`;
    }
    selection.call(behavior.transform, zoomIdentity);
  }
  const observer = new ResizeObserver(layout);
  observer.observe(surface);
  observer.observe(heading);
  observer.observe(footer);
  layout();
  return () => {
    observer.disconnect();
    selection.on('.zoom', null);
    document.body.classList.remove('designers-page');
  };
}
