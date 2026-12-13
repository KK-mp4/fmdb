import MarkdownIt from 'markdown-it';
import readme from '../README.md?raw';
import logoUrl from './fmdb-logo.webp';

const repository = 'https://github.com/KK-mp4/fmdb/blob/main/';
const markdown = new MarkdownIt({ html: true });
const readmeHtml = markdown.render(readme.replace(/^> \[!(NOTE|WARNING)\]\r?$/gm,
  (_, kind: string) => `> **${kind === 'NOTE' ? 'Note' : 'Warning'}**\n>`,
));

export function renderReadme(): HTMLElement {
  // The bundled repository README supplies the logo and contributor links as HTML.
  const template = document.createElement('template');
  template.innerHTML = readmeHtml;
  for (const heading of Array.from(template.content.querySelectorAll('h1, h2, h3, h4, h5'))) {
    const subheading = document.createElement(`h${Number(heading.tagName[1]) + 1}`);
    subheading.append(...Array.from(heading.childNodes));
    heading.replaceWith(subheading);
  }
  template.content.querySelectorAll<HTMLAnchorElement>('a[href]').forEach(link => {
    const href = link.getAttribute('href')!;
    if (!href.startsWith('#')) link.href = new URL(href, repository).href;
  });
  template.content.querySelectorAll<HTMLImageElement>('img[src]').forEach(image => {
    image.removeAttribute('onerror');
    if (image.getAttribute('src') === 'web/fmdb-logo.webp') {
      image.src = logoUrl;
      return;
    }
    image.crossOrigin = 'anonymous';
    image.addEventListener('error', () => image.replaceWith(image.alt), { once: true });
  });
  const article = document.createElement('article');
  article.className = 'about-readme';
  article.append(template.content);
  return article;
}
