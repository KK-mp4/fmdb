import { createServer } from 'node:http';
import { readFile, stat, realpath } from 'node:fs/promises';
import { resolve, relative, isAbsolute, extname } from 'node:path';

const root = await realpath(resolve('dist'));
const port = Number(process.env.FMDB_PORT || 4173);
const types = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.wasm': 'application/wasm',
  '.json': 'application/json', '.txt': 'text/plain; charset=utf-8', '.css': 'text/css', '.svg': 'image/svg+xml', '.ico': 'image/x-icon', '.webp': 'image/webp',
  '.avif': 'image/avif', '.gif': 'image/gif', '.jpeg': 'image/jpeg', '.jpg': 'image/jpeg', '.png': 'image/png', '.zip': 'application/zip',
  '.xlsx': 'application/vnd.openxmlformats-officedocument.spreadsheetml.sheet' };
const server = createServer(async (request, response) => {
  response.setHeader('Cross-Origin-Opener-Policy', 'same-origin');
  response.setHeader('Cross-Origin-Embedder-Policy', 'require-corp');
  response.setHeader('X-Content-Type-Options', 'nosniff');
  response.setHeader('Cache-Control', 'no-store');
  try {
    const url = new URL(request.url, `http://127.0.0.1:${port}`);
    const pathname = decodeURIComponent(url.pathname);
    const appRoute = ['/', '/designers', '/designers/'].includes(pathname) || /^\/open-problems(?:\/[a-z0-9-]+)?\/?$/.test(pathname);
    const path = appRoute ? '/index.html' : pathname;
    const candidate = resolve(root, '.' + path);
    const actual = await realpath(candidate);
    const rel = relative(root, actual);
    if (rel.startsWith('..') || isAbsolute(rel) || !(await stat(actual)).isFile()) throw new Error('Not a static file');
    response.setHeader('Content-Type', types[extname(actual)] || 'application/octet-stream');
    response.end(await readFile(actual));
  } catch { response.statusCode = 404; response.end('Not found'); }
});
server.listen(port, '127.0.0.1', () => console.log(`fmdb preview: http://127.0.0.1:${port}`));
for (const signal of ['SIGINT', 'SIGTERM']) process.on(signal, () => server.close(() => process.exit()));
