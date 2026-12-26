// @ts-check
// Server configuration, read once from environment variables (see .env.example).

import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { defaultStateDir } from './background/store.js';

/**
 * @typedef {object} ServerConfig
 * @property {number} port              HTTP port of the website and gateway
 * @property {'local' | 'lan'} access   local: this computer only; lan: also phones on the same private network
 * @property {string} host              Interface to listen on (127.0.0.1 local, 0.0.0.0 lan)
 * @property {boolean} https            Also serve HTTPS (needs `npm run cert`)
 * @property {number} httpsPort
 * @property {string} certDir           Where `npm run cert` writes the local CA and server certificate
 * @property {string[]} allowedHosts    Extra Host-header names accepted besides this computer's own names
 * @property {string} defaultDevice     Device address the website suggests first ("" = visionx.local)
 * @property {string[]} deviceAllowlist Hostnames accepted as device targets besides *.local
 * @property {boolean} allowLoopbackDevice  Accept 127.0.0.1:<port> as a device (tests, mock device only)
 * @property {boolean} legacyAnthropicKey  ANTHROPIC_API_KEY is still set (1.0): no longer used, the website says so once
 * @property {string} credentialStore   "file" forces the 0600 key file instead of the macOS Keychain
 * @property {string} testProviderUrl   Tests and e2e only: a fake Gemini API (scripts/fake-gemini.mjs) on http://127.0.0.1:<port> instead of Google ("" = off)
 * @property {string} staticDir         Built frontend served by `npm start` ("" = none)
 * @property {string} stateDir          Background credential, settings, lock (store.js)
 * @property {string} libraryDir        The Mac media library (photos and videos copied from the glasses)
 * @property {number} libraryMinFreeBytes  Free space that must remain on the Mac; sync pauses below it
 */

/** @param {string | undefined} value @param {number} fallback */
function intOr(value, fallback) {
  const n = Number.parseInt(value ?? '', 10);
  return Number.isFinite(n) && n > 0 && n < 65536 ? n : fallback;
}

/** @param {string | undefined} value */
function list(value) {
  return (value ?? '')
    .split(',')
    .map((s) => s.trim().toLowerCase())
    .filter(Boolean);
}

/**
 * VISIONX_ACCESS=lan opens the website to the local network. HOST=0.0.0.0
 * (the 1.0 way) means the same. Any other HOST value is ignored: in LAN mode
 * the server listens on all interfaces and filters peers by address.
 * @param {NodeJS.ProcessEnv} env
 * @returns {'local' | 'lan'}
 */
function accessMode(env) {
  const a = env.VISIONX_ACCESS?.trim().toLowerCase();
  if (a === 'lan') return 'lan';
  if (a === 'local') return 'local';
  return env.HOST?.trim() === '0.0.0.0' ? 'lan' : 'local';
}

/**
 * @param {NodeJS.ProcessEnv} env
 * @param {Partial<ServerConfig>} [overrides]
 * @returns {ServerConfig}
 */
export function loadConfig(env = process.env, overrides = {}) {
  const access = overrides.access ?? accessMode(env);
  const stateDir = overrides.stateDir ?? defaultStateDir(env);
  const minFreeMb = Number.parseInt(env.VISIONX_LIBRARY_MIN_FREE_MB ?? '', 10);
  const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
  return {
    port: intOr(env.PORT, 8000),
    access,
    host: access === 'lan' ? '0.0.0.0' : '127.0.0.1',
    https: env.VISIONX_HTTPS === '1',
    httpsPort: intOr(env.HTTPS_PORT, 8443),
    certDir: env.VISIONX_CERT_DIR ? path.resolve(env.VISIONX_CERT_DIR) : path.join(root, 'certs'),
    allowedHosts: list(env.VISIONX_ALLOWED_HOSTS),
    defaultDevice: env.VISIONX_DEVICE?.trim() ?? '',
    deviceAllowlist: list(env.VISIONX_DEVICE_ALLOWLIST),
    allowLoopbackDevice: env.VISIONX_ALLOW_LOOPBACK_DEVICE === '1',
    legacyAnthropicKey: Boolean(env.ANTHROPIC_API_KEY?.trim()),
    credentialStore: env.VISIONX_CREDENTIAL_STORE?.trim().toLowerCase() ?? '',
    // Loopback only, so a mistaken setting can never send keys elsewhere.
    testProviderUrl: /^http:\/\/127\.0\.0\.1:\d{2,5}$/.test(env.VISIONX_TEST_PROVIDER_URL?.trim() ?? '') ? (env.VISIONX_TEST_PROVIDER_URL ?? '').trim() : '',
    staticDir: '',
    stateDir,
    libraryDir: env.VISIONX_LIBRARY_DIR ? path.resolve(env.VISIONX_LIBRARY_DIR) : path.join(stateDir, 'Media'),
    libraryMinFreeBytes: (Number.isFinite(minFreeMb) && minFreeMb >= 0 ? minFreeMb : 500) * 1024 * 1024,
    ...overrides,
  };
}
