import { readFile, writeFile, readdir, mkdir } from 'node:fs/promises';
import { resolve, relative, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { zipSync } from 'fflate';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const output = resolve(process.argv[2] || resolve(root, 'dist/source.zip'));
const files = {};
const allowed = ['crates', 'vendor', 'scripts', 'web', 'migrations', '.github', 'tests', 'licenses', 'catalog', 'schemas', 'resource-packs'];
const standalone = ['Cargo.toml', 'Cargo.lock', 'rust-toolchain.toml', 'package.json', 'pnpm-lock.yaml', 'pnpm-workspace.yaml',
  'vite.config.ts', 'vercel.json', 'tsconfig.json', 'playwright.config.ts', 'LICENSE', 'THIRD_PARTY_NOTICES.md', 'README.md', 'assets.lock.json', '.gitignore', '.gitattributes', 'data/fmdb.sqlite3'];
const settings = { mtime: new Date(2000, 0, 1), level: 6 };
async function add(path) {
  const name = relative(root, path).replaceAll('\\', '/');
  if (name === 'web/pkg' || name.startsWith('web/pkg/') || name.split('/').some(part => ['.vscode', '__pycache__'].includes(part)) || name.includes('/.update-') || name.includes('/__snapshots__/')) return;
  const entries = await readdir(path, { withFileTypes: true });
  for (const entry of entries.sort((a,b) => a.name.localeCompare(b.name, 'en'))) {
    if (entry.isSymbolicLink()) throw new Error('Symlinks cannot be included in source archives');
    if (entry.isDirectory()) await add(resolve(path, entry.name));
    else files[`${name}/${entry.name}`] = [await readFile(resolve(path,entry.name)), settings];
  }
}
for (const directory of allowed) await add(resolve(root, directory));
for (const name of standalone) files[name] = [await readFile(resolve(root,name)), settings];
const sorted = Object.fromEntries(Object.entries(files).sort(([a],[b]) => a.localeCompare(b,'en')));
await mkdir(dirname(output), { recursive: true });
await writeFile(output, zipSync(sorted));
