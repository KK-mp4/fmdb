import { cp, mkdir, writeFile, rm, realpath, lstat } from 'node:fs/promises';
import { resolve, relative, isAbsolute } from 'node:path';

const output = resolve('.vercel/output');
await mkdir(output, { recursive: true });
const root = await realpath(process.cwd());
const actualOutput = await realpath(output);
const outputRelative = relative(root, actualOutput);
if (outputRelative.startsWith('..') || isAbsolute(outputRelative)) throw new Error('Vercel output escapes workspace');
const staticDirectory = resolve(output, 'static');
try {
  const info = await lstat(staticDirectory);
  if (info.isSymbolicLink()) throw new Error('Refusing to replace a symlinked static directory');
  const actualStatic = await realpath(staticDirectory);
  const rel = relative(actualOutput, actualStatic);
  if (rel !== 'static') throw new Error('Static output resolves outside the intended directory');
  await rm(actualStatic, { force: true, recursive: true });
} catch (error) { if (error.code !== 'ENOENT') throw error; }
await cp(resolve('dist'), staticDirectory, { recursive: true });
await writeFile(resolve(output, 'config.json'), JSON.stringify({ version: 3, routes: [
  { src: '/(.*)', headers: { 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp', 'X-Content-Type-Options': 'nosniff' }, continue: true },
  { handle: 'filesystem' },
  { src: '/', dest: '/index.html' },
  { src: '/designers/?', dest: '/index.html' },
  { src: '/open-problems(?:/[a-z0-9-]+)?/?', dest: '/index.html' },
] }, null, 2) + '\n');
console.log('Prepared Vercel static Build Output API artifact');
