// Local license server for testing the add-on without Cloudflare.
//
//   node tools/dev-server.mjs [--port 8787] [--data dev-data] [--keys <dir from keygen>]
//
// Data is kept in <data>/store.json. Secrets come from environment variables
// (the same names as on Cloudflare); LICENSE_PRIVATE_KEY defaults to
// <keys>/license-private.jwk and ADMIN_TOKEN to "dev".
// In Archicad point the add-on at it: settings.json "licenseServer": "http://127.0.0.1:8787".
//
// Make a key for testing:
//   curl -X POST http://127.0.0.1:8787/v1/admin/issue -H "Authorization: Bearer dev" -d "{\"edition\":\"team\"}"
import { createServer } from 'node:http';
import { readFileSync, writeFileSync, mkdirSync, existsSync } from 'node:fs';
import { join } from 'node:path';
import { createApp } from '../src/app.js';
import { MemoryStore } from '../src/store.js';

const args = process.argv.slice(2);
const opt = (name, fallback) => {
  const i = args.indexOf(name);
  return i >= 0 && args[i + 1] ? args[i + 1] : fallback;
};
const port = Number(opt('--port', '8787'));
const dataDir = opt('--data', 'dev-data');
const keysDir = opt('--keys', dataDir);

mkdirSync(dataDir, { recursive: true });
const storeFile = join(dataDir, 'store.json');
const store = new MemoryStore(existsSync(storeFile) ? JSON.parse(readFileSync(storeFile, 'utf8')) : undefined);

const env = { ...process.env };
if (!env.LICENSE_PRIVATE_KEY) {
  const file = join(keysDir, 'license-private.jwk');
  if (!existsSync(file)) {
    console.error(`No ${file}: run "node tools/keygen.mjs ${keysDir}" first.`);
    process.exit(1);
  }
  env.LICENSE_PRIVATE_KEY = readFileSync(file, 'utf8');
}
env.ADMIN_TOKEN ||= 'dev';

const handle = createApp({ store, env });

createServer(async (req, res) => {
  const chunks = [];
  for await (const c of req) chunks.push(c);
  const body = chunks.length ? Buffer.concat(chunks) : undefined;
  const request = new Request(`http://127.0.0.1:${port}${req.url}`, {
    method: req.method,
    headers: req.headers,
    body: req.method === 'GET' || req.method === 'HEAD' ? undefined : body,
  });
  const response = await handle(request);
  writeFileSync(storeFile, JSON.stringify(store.data, null, 1));
  res.writeHead(response.status, Object.fromEntries(response.headers));
  res.end(Buffer.from(await response.arrayBuffer()));
  console.log(new Date().toISOString(), req.method, req.url, response.status);
}).listen(port, '127.0.0.1', () => console.log(`NordLabAI license dev server on http://127.0.0.1:${port}`));
