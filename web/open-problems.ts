import MarkdownIt from 'markdown-it';

const markdown = new MarkdownIt({ html: false });
const sources = import.meta.glob<string>('./open-problems/*.md', {
  eager: true, import: 'default', query: '?raw',
});
const images = import.meta.glob<string>('./open-problems/**/*.{avif,gif,jpeg,jpg,png,svg,webp}', {
  eager: true, import: 'default', query: '?url&no-inline',
});
const imageUrls = new Map(Object.entries(images).map(([path, url]) => [
  new URL(path, location.origin).pathname, url,
]));

export const openProblems = new Map<string, { title: string; content: DocumentFragment }>();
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

  // Resolve relative image paths against the Markdown file before using Vite's asset URLs.
  const sourceUrl = new URL(path, location.origin);
  content.querySelectorAll('img').forEach(image => {
    const src = image.getAttribute('src');
    if (!src) return;
    let imageUrl: URL;
    try {
      imageUrl = new URL(src, sourceUrl);
    } catch {
      return;
    }
    if (imageUrl.origin !== sourceUrl.origin) return;
    const builtUrl = imageUrls.get(imageUrl.pathname);
    if (builtUrl) image.setAttribute('src', builtUrl + imageUrl.search + imageUrl.hash);
  });
  openProblems.set(slug, { title, content });
}
