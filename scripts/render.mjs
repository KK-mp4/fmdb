import { readFile, writeFile } from 'node:fs/promises';
import { createServer } from 'vite';
import { chromium } from '@playwright/test';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const args = process.argv.slice(2);
const value = name => args[args.indexOf(name) + 1];
if (!args.includes('--input') || !args.includes('--output')) throw new Error('Usage: node scripts/render.mjs --input <litematic> --output <webp>');
const input = await readFile(resolve(value('--input')));
const blockCount = args.includes('--block-count') ? value('--block-count') : '0';
let server;
let browser;
try {
  server = await createServer({
    configFile: resolve(root, 'vite.config.ts'), logLevel: 'error',
    optimizeDeps: { noDiscovery: true, include: [] },
    server: { host: '127.0.0.1', port: 0, strictPort: false },
    plugins: [{ name: 'fmdb-thumbnail-input', configureServer(server) {
      server.middlewares.use((request, response, next) => {
        if (request.url !== '/__fmdb_input') return next();
        response.setHeader('Content-Type', 'application/octet-stream');
        response.setHeader('X-FMDB-Block-Count', blockCount);
        response.end(input);
      });
    } }],
  });
  await server.listen();
  const address = server.httpServer.address();
  browser = await chromium.launch({ headless: true, args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--disable-gpu-sandbox'] });
  const page = await browser.newPage({ viewport: { width: 640, height: 480 }, deviceScaleFactor: 1 });
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  await page.goto(`http://127.0.0.1:${address.port}/render.html`);
  await page.waitForFunction(() => typeof window.fmdbRender === 'function', { timeout: 30000 });
  const data = await page.evaluate(async () => await window.fmdbRender());
  if (errors.length) throw new Error(errors.join('\n'));
  const bytes = Buffer.from(data, 'base64');
  if (bytes.length < 100) throw new Error('Renderer produced an empty image');
  await writeFile(resolve(value('--output')), bytes);
} finally {
  await browser?.close();
  await server?.close();
}
