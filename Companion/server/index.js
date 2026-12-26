// @ts-check
// Entry point: `npm start` (built site, port 8000), `npm run dev:server`
// (gateway only, port 8787, behind Vite), or the macOS LaunchAgent
// (scripts/macos/install-launchagent.sh).

import { existsSync, readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { accessInfo } from './access.js';
import { createServer } from './app.js';
import { StateStore } from './background/store.js';
import { loadConfig } from './config.js';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const envFile = path.join(root, '.env');
if (existsSync(envFile)) process.loadEnvFile(envFile);

const dev = process.env.VISIONX_DEV === '1';
const dist = path.join(root, 'dist');
const config = loadConfig(process.env, {
  ...(dev ? { port: Number(process.env.GATEWAY_PORT) || 8787, access: /** @type {const} */ ('local'), https: false } : {}),
  staticDir: !dev && existsSync(path.join(dist, 'index.html')) ? dist : '',
});

// One gateway per user: a second one (a terminal `npm start` next to the
// LaunchAgent) would open a second connection to the glasses. Exit code 0
// tells launchd not to restart it.
const store = new StateStore(config.stateDir);
const other = store.acquireLock();
if (other !== null) {
  console.error(`[visionx] another gateway is already running (pid ${other}); not starting a second one.`);
  process.exit(0);
}

if (!dev && !config.staticDir) {
  console.warn('[visionx] dist/ is missing: run `npm run build` first, or `npm run dev` for development.');
}

/** @type {{ key: Buffer, cert: Buffer } | null} */
let tls = null;
if (config.https) {
  const key = path.join(config.certDir, 'server.key');
  const cert = path.join(config.certDir, 'server.crt');
  if (existsSync(key) && existsSync(cert)) {
    tls = { key: readFileSync(key), cert: readFileSync(cert) };
  } else {
    console.warn(`[visionx] VISIONX_HTTPS=1 but ${config.certDir} has no certificate: run \`npm run cert\`. Serving HTTP only.`);
  }
}

const { server, secureServer, restoreBackground, close, ai } = createServer(config, { tls });

/** @param {import('node:net').Server} s @param {number} port @param {string} what */
function listen(s, port, what) {
  return new Promise((resolve) => {
    s.once('error', (/** @type {NodeJS.ErrnoException} */ err) => {
      console.error(`[visionx] cannot listen on port ${port} for ${what}: ${err.code ?? err.message}`);
      store.releaseLock();
      process.exit(1); // launchd retries after its throttle interval
    });
    s.listen(port, config.host, () => resolve(undefined));
  });
}

await listen(server, config.port, 'HTTP');
if (secureServer) await listen(secureServer, config.httpsPort, 'HTTPS');

console.log(`[visionx] ${dev ? 'gateway (development)' : 'website'}: http://localhost:${config.port}/${secureServer ? `  https://localhost:${config.httpsPort}/` : ''}`);
{
  const s = await ai.status();
  const keys = s.providers.filter((p) => p.configured).map((p) => p.id);
  console.log(`[visionx] AI: active ${s.provider} (${s.model}); keys set for ${keys.join(', ') || 'no provider'} (Connection & AI Settings → AI provider); stored in ${s.storage.location}`);
}
if (config.testProviderUrl) console.warn(`[visionx] TEST MODE: AI requests go to the fake provider at ${config.testProviderUrl}, not to the real APIs.`);
console.log(`[visionx] state folder: ${config.stateDir}`);
console.log(`[visionx] media library: ${config.libraryDir} (a copy; the microSD card keeps the originals)`);
if (config.access === 'lan') {
  const info = await accessInfo(config, secureServer !== null);
  const urls = [...info.urls.https, ...info.urls.http];
  console.log(`[visionx] LAN access ON (private networks only): ${urls.join('  ') || 'no private IPv4 address found'}`);
} else {
  console.log('[visionx] LAN access off (this computer only). Set VISIONX_ACCESS=lan in .env for phones.');
}
if (!dev) void restoreBackground();

function shutdown() {
  close();
  server.close();
  secureServer?.close();
  store.releaseLock();
  process.exit(0);
}
process.on('SIGINT', shutdown);
process.on('SIGTERM', shutdown);
process.on('exit', () => store.releaseLock());
