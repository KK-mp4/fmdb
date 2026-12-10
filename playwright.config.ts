import { defineConfig } from '@playwright/test';
export default defineConfig({
  testDir: './tests/browser',
  workers: 1,
  timeout: 120000,
  expect: { timeout: 30000 },
  use: { baseURL: 'http://127.0.0.1:4173', viewport: { width: 1280, height: 960 },
    launchOptions: { args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--disable-gpu-sandbox'] },
    screenshot: 'only-on-failure', trace: 'retain-on-failure' },
  projects: [
    { name: 'production', testMatch: ['archive.spec.ts', 'designers.spec.ts'] },
    { name: 'development', testMatch: 'development.spec.ts', use: { baseURL: 'http://127.0.0.1:5175' } },
  ],
  webServer: [
    { command: 'node scripts/serve.mjs', url: 'http://127.0.0.1:4173', reuseExistingServer: !process.env.CI },
    { command: 'pnpm dev --port 5175 --strictPort', url: 'http://127.0.0.1:5175', reuseExistingServer: !process.env.CI },
  ],
});
