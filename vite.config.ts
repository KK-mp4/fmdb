import { defineConfig } from 'vite';
import { readFile } from 'node:fs/promises';
import { resolve } from 'node:path';
import wasm from 'vite-plugin-wasm';

const root = process.cwd();
export default defineConfig({
  root: resolve(root, 'web'),
  publicDir: resolve(root, '.cache/site'),
  // Prebundling relocates Nucleation's import.meta.url without its sibling WASM.
  // Serve these packages at their original module URLs during development.
  optimizeDeps: { exclude: ['schematic-renderer', 'nucleation'] },
  plugins: [wasm(), {
    name: 'fmdb-local-assets',
    configureServer(server) {
      server.middlewares.use(async (request, response, next) => {
        if (request.url?.split('?')[0] !== '/assets/vanilla-tweaks-1.20.4.zip') return next();
        try {
          response.setHeader('Content-Type', 'application/zip');
          response.end(await readFile(resolve(root, '.cache/assets/vanilla-tweaks-1.20.4.zip')));
        } catch { response.statusCode = 404; response.end('Run pnpm assets first'); }
      });
    },
  }],
  server: {
    host: '127.0.0.1',
    headers: { 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' },
  },
  build: { outDir: resolve(root, 'dist'), emptyOutDir: true, target: 'es2022',
    rollupOptions: { input: { app: resolve(root, 'web/index.html') } } },
});
