import MarkdownIt from 'markdown-it';

const markdown = new MarkdownIt({ html: false });
const sources = import.meta.glob<string>('./open-problems/*/README.md', {
  eager: true, import: 'default', query: '?raw',
});
const assets = import.meta.glob<string>('./open-problems/*/assets/*', {
  eager: true, import: 'default', query: '?url&no-inline',
});
const urls = new Map(Object.entries(assets).map(([path, url]) => [
  new URL(path, location.origin).pathname, url,
]));
for (const path of Object.keys(sources)) {
  const pathname = new URL(path, location.origin).pathname;
  urls.set(pathname, pathname.slice(0, -'/README.md'.length));
}

export const openProblems = new Map<string, { title: string; goal: string; content: DocumentFragment }>();
for (const [path, source] of Object.entries(sources)) {
  const sourceUrl = new URL(path, location.origin);
  const slug = sourceUrl.pathname.split('/')[2];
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

  content.querySelectorAll('h2, h3, h4, h5, h6').forEach(heading => {
    heading.id = heading.textContent!.trim().toLowerCase().replace(/[^\w\s-]/g, '').replace(/\s+/g, '-');
  });
  const goalHeading = content.querySelector('h2#goal');
  const goalParts: string[] = [];
  for (let node = goalHeading?.nextElementSibling; node && !/^H[12]$/.test(node.tagName); node = node.nextElementSibling) {
    if (node.textContent?.trim()) goalParts.push(node.textContent.trim());
  }
  const goal = goalParts.join(' ').replace(/\s+/g, ' ');

  // Keep links relative to the README in the repository and use site routes and Vite URLs in the browser.
  content.querySelectorAll('img, a[href]').forEach(element => {
    const attribute = element.tagName === 'IMG' ? 'src' : 'href';
    const src = element.getAttribute(attribute);
    if (!src) return;
    let target: URL;
    try {
      target = new URL(src, sourceUrl);
    } catch {
      return;
    }
    if (target.origin !== sourceUrl.origin) return;
    const url = urls.get(target.pathname);
    if (url) element.setAttribute(attribute, url + target.search + target.hash);
  });
  openProblems.set(slug, { title, goal, content });
}
