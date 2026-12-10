import MarkdownIt from 'markdown-it';

const markdown = new MarkdownIt({ html: false });
const sources = import.meta.glob<string>('./open-problems/*.md', {
  eager: true, import: 'default', query: '?raw',
});
const assets = import.meta.glob<string>('./open-problems/**/*.{avif,gif,jpeg,jpg,png,svg,webp,xlsx}', {
  eager: true, import: 'default', query: '?url&no-inline',
});
const assetUrls = new Map(Object.entries(assets).map(([path, url]) => [
  new URL(path, location.origin).pathname, url,
]));

export const openProblems = new Map<string, { title: string; goal: string; content: DocumentFragment }>();
for (const [path, source] of Object.entries(sources)) {
  const slug = path.slice('./open-problems/'.length, -'.md'.length);
  const template = document.createElement('template');
  template.innerHTML = markdown.render(source);
  const content = template.content;
  const heading = content.querySelector('h1');
  const title = heading?.textContent?.trim() || slug.replaceAll('-', ' ');
  if (!heading) {
    const fallback = document.createElement('h1');
    fallback.textContent = title;
    content.prepend(fallback);
  }

  const goalHeading = Array.from(content.querySelectorAll('h2')).find(node => node.textContent?.trim().toLowerCase() === 'goal');
  const goalParts: string[] = [];
  for (let node = goalHeading?.nextElementSibling; node && !/^H[12]$/.test(node.tagName); node = node.nextElementSibling) {
    if (node.textContent?.trim()) goalParts.push(node.textContent.trim());
  }
  const goal = goalParts.join(' ').replace(/\s+/g, ' ');

  // Resolve relative images and attachments against the Markdown file before using Vite's asset URLs.
  const sourceUrl = new URL(path, location.origin);
  content.querySelectorAll('img, a[href]').forEach(element => {
    const attribute = element.tagName === 'IMG' ? 'src' : 'href';
    const src = element.getAttribute(attribute);
    if (!src) return;
    let imageUrl: URL;
    try {
      imageUrl = new URL(src, sourceUrl);
    } catch {
      return;
    }
    if (imageUrl.origin !== sourceUrl.origin) return;
    const builtUrl = assetUrls.get(imageUrl.pathname);
    if (builtUrl) element.setAttribute(attribute, builtUrl + imageUrl.search + imageUrl.hash);
  });
  openProblems.set(slug, { title, goal, content });
}
