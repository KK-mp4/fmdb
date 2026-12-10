import { defineConfig } from 'vite';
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
    name: 'page-routes',
    configureServer(server) {
      server.middlewares.use((request, _response, next) => {
        const path = request.url?.split('?', 1)[0];
        // Page names also match TS modules; serve the app for document requests.
        if (path && /^\/(?:designers|open-problems(?:\/[a-z0-9-]+)?)\/?$/.test(path)
            && request.headers.accept?.includes('text/html')) request.url = '/index.html';
        next();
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
