// @ts-check
// Where the gateway keeps AI provider API keys.
//
//   macOS   the login Keychain: generic passwords with service
//           "VisionX Companion AI" and account gemini (1.0 also used openai /
//           anthropic: those entries are left in place, unused)
//           (Keychain Access → search "VisionX Companion AI"). Written through
//           /usr/bin/security reading its command from stdin, so the key is
//           never in a process argument list.
//   other   (or VISIONX_CREDENTIAL_STORE=file) ai-credentials.json in the
//           gateway's state folder, mode 0600 in a 0700 folder: readable only
//           by your user, outside the project folder and Git.
//
// Keys are only ever read by the gateway. No route returns one; the browser
// only learns whether a key is configured.

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';

export const KEYCHAIN_SERVICE = 'VisionX Companion AI';
const SECURITY = '/usr/bin/security';

/**
 * @typedef {import('./catalog.js').ProviderId} ProviderId
 * @typedef {ProviderId | 'visionx-pairing'} Account  a provider's API key, or the glasses' pairing code (server/device/pairing.js)
 * @typedef {{
 *   kind: 'keychain' | 'file' | 'memory',
 *   location: string,
 *   get(provider: Account): Promise<string | null>,
 *   set(provider: Account, key: string): Promise<void>,
 *   clear(provider: Account): Promise<void>,
 * }} CredentialStore
 * @typedef {(args: string[], stdin?: string) => Promise<{ code: number, stdout: string }>} SecurityRunner
 */

export class CredentialError extends Error {}

/** API keys are opaque tokens: letters, digits and . _ - only (also keeps them safe in the Keychain command line). */
export const KEY_PATTERN = /^[A-Za-z0-9._-]{16,512}$/;

/**
 * The real /usr/bin/security. Refused while VISIONX_TEST_GUARD=1 (set by
 * test/setup.js): tests inject their own runner and never reach the login
 * Keychain, even through a server built with default dependencies.
 * @type {SecurityRunner}
 */
const runSecurity = (args, stdin) =>
  new Promise((resolve, reject) => {
    if (process.env.VISIONX_TEST_GUARD === '1') {
      reject(new CredentialError('test guard: the macOS Keychain is not used in tests'));
      return;
    }
    const child = spawn(SECURITY, args, { stdio: ['pipe', 'pipe', 'ignore'] });
    let stdout = '';
    child.stdout.setEncoding('utf8');
    child.stdout.on('data', (d) => {
      if (stdout.length < 4096) stdout += d;
    });
    child.on('error', reject);
    child.on('close', (code) => resolve({ code: code ?? 1, stdout }));
    child.stdin.end(stdin ?? '');
  });

/**
 * @param {{ run?: SecurityRunner, keychain?: string }} [options]  tests inject the runner; `keychain` selects a keychain file
 * @returns {CredentialStore}
 */
export function keychainStore(options = {}) {
  const run = options.run ?? runSecurity;
  const kc = options.keychain ? [options.keychain] : [];
  /** @type {Map<Account, string | null>} */
  const cache = new Map();
  return {
    kind: 'keychain',
    location: `macOS Keychain${options.keychain ? ` (${options.keychain})` : ' (login keychain)'}, service “${KEYCHAIN_SERVICE}”`,
    async get(provider) {
      if (cache.has(provider)) return cache.get(provider) ?? null;
      const r = await run(['find-generic-password', '-s', KEYCHAIN_SERVICE, '-a', provider, '-w', ...kc]);
      const key = r.code === 0 ? r.stdout.trim() : null;
      if (r.code !== 0 && r.code !== 44) throw new CredentialError('The macOS Keychain could not be read (is it locked?).');
      const valid = key && KEY_PATTERN.test(key) ? key : null;
      cache.set(provider, valid);
      return valid;
    },
    async set(provider, key) {
      if (!KEY_PATTERN.test(key)) throw new CredentialError('Not a valid API key.');
      const target = kc.length ? ` "${kc[0].replaceAll('"', '')}"` : '';
      const label = provider === 'visionx-pairing' ? 'VisionX Companion: glasses pairing code' : `VisionX Companion: ${provider} API key`;
      await run(['-i'], `add-generic-password -U -s "${KEYCHAIN_SERVICE}" -a "${provider}" -l "${label}" -w "${key}"${target}\n`);
      // `security -i` does not report the inner command's result: read it back.
      cache.delete(provider);
      const r = await run(['find-generic-password', '-s', KEYCHAIN_SERVICE, '-a', provider, '-w', ...kc]);
      if (r.code !== 0 || r.stdout.trim() !== key) throw new CredentialError('The key could not be saved in the macOS Keychain.');
      cache.set(provider, key);
    },
    async clear(provider) {
      const r = await run(['delete-generic-password', '-s', KEYCHAIN_SERVICE, '-a', provider, ...kc]);
      if (r.code !== 0 && r.code !== 44) throw new CredentialError('The key could not be removed from the macOS Keychain.');
      cache.set(provider, null);
    },
  };
}

/** @param {string} dir the gateway's state folder @returns {CredentialStore} */
export function fileStore(dir) {
  const file = path.join(dir, 'ai-credentials.json');
  /** @returns {Record<string, string>} */
  const read = () => {
    try {
      const v = JSON.parse(fs.readFileSync(file, 'utf8'));
      return v && typeof v === 'object' ? v : {};
    } catch {
      return {};
    }
  };
  /** @param {Record<string, string>} all */
  const write = (all) => {
    fs.mkdirSync(dir, { recursive: true, mode: 0o700 });
    const temp = `${file}.${process.pid}.tmp`;
    fs.writeFileSync(temp, JSON.stringify(all, null, 2), { mode: 0o600 });
    fs.chmodSync(temp, 0o600);
    fs.renameSync(temp, file);
  };
  return {
    kind: 'file',
    location: file,
    async get(provider) {
      const key = read()[provider];
      return typeof key === 'string' && KEY_PATTERN.test(key) ? key : null;
    },
    async set(provider, key) {
      if (!KEY_PATTERN.test(key)) throw new CredentialError('Not a valid API key.');
      write({ ...read(), [provider]: key });
    },
    async clear(provider) {
      const all = read();
      if (!(provider in all)) return;
      delete all[provider];
      if (Object.keys(all).length) write(all);
      else fs.rmSync(file, { force: true });
    },
  };
}

/** For tests. @returns {CredentialStore} */
export function memoryStore() {
  /** @type {Map<Account, string>} */
  const keys = new Map();
  return {
    kind: 'memory',
    location: 'memory (tests)',
    async get(provider) {
      return keys.get(provider) ?? null;
    },
    async set(provider, key) {
      if (!KEY_PATTERN.test(key)) throw new CredentialError('Not a valid API key.');
      keys.set(provider, key);
    },
    async clear(provider) {
      keys.delete(provider);
    },
  };
}

/** Whether /usr/bin/security (the macOS Keychain) can be used. */
export function keychainAvailable() {
  return process.platform === 'darwin' && fs.existsSync(SECURITY);
}

/**
 * The macOS Keychain when available, otherwise the 0600 file.
 * @param {{ stateDir: string, prefer?: string }} options  prefer: VISIONX_CREDENTIAL_STORE ("file" or "keychain")
 */
export function defaultCredentialStore({ stateDir, prefer }) {
  if (prefer !== 'file' && keychainAvailable()) return keychainStore();
  return fileStore(stateDir);
}
