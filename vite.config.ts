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
  plugins: [wasm()],
  server: {
    host: '127.0.0.1',
    headers: { 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' },
  },
  build: { outDir: resolve(root, 'dist'), emptyOutDir: true, target: 'es2022',
    rollupOptions: { input: { app: resolve(root, 'web/index.html') } } },
});
