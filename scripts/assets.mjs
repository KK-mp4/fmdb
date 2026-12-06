import { readFile, writeFile, mkdir } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import { get } from 'node:https';
import { rootCertificates } from 'node:tls';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { unzipSync, zipSync, strFromU8, strToU8 } from 'fflate';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const version = '1.20.4';
const lockPath = resolve(root, 'assets.lock.json');
const output = resolve(root, '.cache/assets/vanilla-1.20.4.zip');
const combinedOutput = resolve(root, '.cache/assets/fmdb-1.20.4.zip');
const overrides = resolve(root, 'resource-packs/programmer-art.zip');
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
let verified = false;
if (lock) {
  if (lock.mc_version !== version) throw new Error('Unexpected locked resource-pack version');
  try {
    const bytes = await readFile(output);
    if (hash(bytes) === lock.pack_sha256) { console.log(`Vanilla ${version} assets verified (${bytes.length} bytes)`); verified = true; }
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
if (!verified) {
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
}

// The supplied pack is an overlay: retain vanilla models and textures for assets
// it does not replace. Use one complete pack in both live and thumbnail renders.
const merged = unzipSync(await readFile(output));
const overlayBytes = await readFile(overrides);
const overlay = unzipSync(overlayBytes);
if (!overlay['pack.mcmeta']) throw new Error('Programmer Art pack.mcmeta must be at the ZIP root');
for (const [name, bytes] of Object.entries(overlay)) {
  if (name.startsWith('/') || name.includes('\\') || name.split('/').includes('..')) throw new Error(`Invalid resource-pack path: ${name}`);
  if (name.startsWith('assets/') || name === 'CREDITS.txt') merged[name] = bytes;
}

function editBlockModel(name, edit) {
  const path = `assets/minecraft/models/block/${name}.json`;
  const model = JSON.parse(strFromU8(merged[path]));
  edit(model);
  merged[path] = strToU8(JSON.stringify(model));
}

// The side sprite points right. The east face of the north-facing model needs
// a horizontal mirror so both side arrows point south, toward the output.
for (const name of ['observer', 'observer_on']) {
  editBlockModel(name, model => {
    const { east, west } = model.elements[0].faces;
    east.uv = [16, 0, 0, 16];
    west.uv = [0, 0, 16, 16];
    delete east.rotation;
    delete west.rotation;
  });
}
editBlockModel('piston_head_sticky', model => {
  const plate = model.elements[0].faces;
  plate.south.texture = plate.north.texture;
});
editBlockModel('piston_head_short_sticky', model => {
  model.textures.unsticky = model.textures.platform;
});

merged['pack.mcmeta'] = strToU8(JSON.stringify({ pack: { pack_format: 22, description: 'fmdb: Programmer Art with Vanilla Tweaks observer and sticky-piston details' } }));
// Catch unresolved texture/parent references in the supplied models before rendering.
for (const name of Object.keys(overlay)) {
  if (!/^assets\/minecraft\/models\/.*\.json$/.test(name)) continue;
  const model = JSON.parse(strFromU8(merged[name]));
  const path = (value, kind, extension) => {
    const [namespace, relative] = value.includes(':') ? value.split(':') : ['minecraft', value];
    return `assets/${namespace}/${kind}/${relative}.${extension}`;
  };
  if (model.parent && !model.parent.startsWith('builtin/') && !merged[path(model.parent, 'models', 'json')]) throw new Error(`Missing parent ${model.parent} in ${name}`);
  for (const texture of Object.values(model.textures ?? {})) {
    if (!texture.startsWith('#') && !merged[path(texture, 'textures', 'png')]) throw new Error(`Missing texture ${texture} in ${name}`);
  }
}
const combined = {};
for (const name of Object.keys(merged).sort()) combined[name] = [merged[name], { mtime: new Date(2000, 0, 1), level: 6 }];
const packed = zipSync(combined);
await writeFile(combinedOutput, packed);
lock.overlay_sha256 = hash(overlayBytes);
lock.renderer_pack_sha256 = hash(packed);
await writeFile(lockPath, JSON.stringify(lock, null, 2) + '\n');
console.log(`Prepared Programmer Art renderer pack (${packed.length} bytes, ${lock.renderer_pack_sha256})`);
