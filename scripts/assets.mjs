import { readFile, writeFile, mkdir } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import { get } from 'node:https';
import { rootCertificates } from 'node:tls';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { unzipSync, zipSync, strToU8 } from 'fflate';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const version = '1.20.4';
const lockPath = resolve(root, 'assets.lock.json');
const output = resolve(root, '.cache/assets/vanilla-1.20.4.zip');
const hash = (bytes, algorithm = 'sha256') => createHash(algorithm).update(bytes).digest('hex');
const ca = process.env.SSL_CERT_FILE ? [await readFile(process.env.SSL_CERT_FILE, 'utf8'), ...rootCertificates] : undefined;

async function download(url, redirects = 0) {
  if (redirects > 5 || new URL(url).protocol !== 'https:') throw new Error('Invalid asset redirect');
  return new Promise((accept, reject) => {
    const request = get(url, { ca, headers: { 'User-Agent': 'fmdb/0.1' } }, async response => {
      if ([301, 302, 307, 308].includes(response.statusCode)) {
        response.resume();
        try { accept(await download(new URL(response.headers.location, url).href, redirects + 1)); } catch (error) { reject(error); }
        return;
      }
      if (response.statusCode !== 200) { response.resume(); reject(new Error(`HTTP ${response.statusCode} fetching assets`)); return; }
      const chunks = [];
      for await (const chunk of response) chunks.push(chunk);
      accept(Buffer.concat(chunks));
    });
    request.setTimeout(120000, () => request.destroy(new Error('Asset download timed out')));
    request.on('error', reject);
  });
}

let lock;
try { lock = JSON.parse(await readFile(lockPath, 'utf8')); } catch (error) { if (error.code !== 'ENOENT') throw error; }
if (lock) {
  if (lock.mc_version !== version) throw new Error('Unexpected locked resource-pack version');
  try {
    const bytes = await readFile(output);
    if (hash(bytes) === lock.pack_sha256) { console.log(`Vanilla ${version} assets verified (${bytes.length} bytes)`); process.exit(0); }
  } catch (error) { if (error.code !== 'ENOENT') throw error; }
} else {
  const manifest = JSON.parse(await download('https://piston-meta.mojang.com/mc/game/version_manifest_v2.json'));
  const release = manifest.versions.find(entry => entry.id === version);
  if (!release) throw new Error(`Mojang manifest does not contain ${version}`);
  const metadata = await download(release.url);
  if (hash(metadata, 'sha1') !== release.sha1) throw new Error('Mojang version metadata checksum mismatch');
  const client = JSON.parse(metadata).downloads.client;
  lock = { mc_version: version, client_url: client.url, client_sha1: client.sha1, pack_sha256: '' };
}
const client = await download(lock.client_url);
if (hash(client, 'sha1') !== lock.client_sha1) throw new Error('Minecraft client checksum mismatch');
const contents = unzipSync(client, { filter: entry => /^assets\/minecraft\/(blockstates\/|models\/block\/|textures\/(block|colormap)\/)/.test(entry.name) });
const files = {};
const settings = { mtime: new Date(2000, 0, 1, 0, 0, 0), level: 6 };
files['pack.mcmeta'] = [strToU8(JSON.stringify({ pack: { pack_format: 22, description: 'Minecraft 1.20.4 vanilla blocks — fmdb' } })), settings];
for (const name of Object.keys(contents).sort()) files[name] = [contents[name], settings];
const packed = zipSync(files);
const digest = hash(packed);
if (lock.pack_sha256 && lock.pack_sha256 !== digest) throw new Error('Generated resource pack differs from assets.lock.json');
lock.pack_sha256 = digest;
await mkdir(dirname(output), { recursive: true });
await writeFile(output, packed);
await writeFile(lockPath, JSON.stringify(lock, null, 2) + '\n');
console.log(`Prepared pinned vanilla ${version} block assets (${packed.length} bytes)`);
