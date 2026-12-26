// @ts-check
// Starts the mock device and the website server on free loopback ports.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { WebSocket } from 'ws';
import { createServer } from '../server/app.js';
import { loadConfig } from '../server/config.js';
import { createMockDevice } from '../mock/mockDevice.js';
import { memoryStore } from '../server/ai/credentials.js';
import { FAKE_KEY, startFakeGemini } from '../scripts/fake-gemini.mjs';

/** Headers every state-changing request from the website carries. */
export const CSRF = { 'X-VisionX-Request': '1' };

/**
 * @param {{
 *   gemini?: Awaited<ReturnType<typeof startFakeGemini>>,
 *   geminiKey?: string | null,
 *   ai?: Parameters<typeof createServer>[1] extends infer D ? D extends { ai?: infer A } ? A : never : never,
 *   mock?: Parameters<typeof createMockDevice>[0],
 *   device?: ReturnType<typeof createMockDevice>,
 *   stateDir?: string,
 *   config?: Partial<import('../server/config.js').ServerConfig>,
 *   library?: { freeBytes?: (dir: string) => number | null, backoffMs?: number[], reconcileMs?: number, fullReconcileMs?: number, startingRetryMs?: number, thumbnailer?: import('../server/media/thumbnail.js').Thumbnailer | null },
 *   pairingKeychain?: import('../server/ai/credentials.js').CredentialStore | null,
 *   sessionOptions?: { statusPollMs?: number },
 *   peerAddress?: (req: import('node:http').IncomingMessage) => string | undefined,
 *   listenHost?: string,
 * }} [options]  pairingKeychain: default null (the 0600 file): tests never use the real Keychain.
 *   gemini: a FAKE Gemini API (scripts/fake-gemini.mjs; one is started per stack by default): no
 *   request ever reaches Google. geminiKey: the key in the (memory) key store, default the fake's
 *   key; null = none. The startup checks (internet, key) run only with ai.startChecks: true.
 */
export async function startStack(options = {}) {
  const device = options.device ?? createMockDevice(options.mock);
  const devicePort = options.device ? /** @type {import('node:net').AddressInfo} */ (device.server.address()).port : await device.listen();
  const stateDir = options.stateDir ?? fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-test-'));
  /** @type {string[]} */
  const logs = [];
  const config = loadConfig({}, { port: 0, allowLoopbackDevice: true, stateDir, ...options.config });
  const ownGemini = options.gemini === undefined;
  const gemini = options.gemini ?? (await startFakeGemini());
  // Never the real Keychain in tests.
  const credentials = options.ai?.credentials ?? memoryStore();
  const key = options.geminiKey === undefined ? FAKE_KEY : options.geminiKey;
  if (key && !options.ai?.credentials) await credentials.set('gemini', key);
  const stack = createServer(config, {
    ai: { credentials, baseUrl: gemini.url, statusIntervalMs: 0, startChecks: false, ...options.ai },
    log: (line) => logs.push(line),
    sessionOptions: { heartbeatMs: 200, silenceMs: 1500, maxBackoffMs: 400, idleGraceMs: 300, ...options.sessionOptions },
    restoreRetryMs: 200,
    library: options.library,
    pairing: { keychain: options.pairingKeychain ?? null },
    peerAddress: options.peerAddress,
  });
  const { server } = stack;
  await new Promise((resolve) => server.listen(0, options.listenHost ?? '127.0.0.1', () => resolve(undefined)));
  const port = /** @type {import('node:net').AddressInfo} */ (server.address()).port;
  const base = `http://127.0.0.1:${port}`;
  return {
    ...stack,
    device,
    gemini,
    devicePort,
    deviceHost: `127.0.0.1:${devicePort}`,
    logs,
    base,
    port,
    stateDir,
    get auth() {
      return { Authorization: `Bearer ${device.token}` };
    },
    /** @param {string} path @param {RequestInit} [init] */
    fetch: (path, init) => fetch(base + path, init),
    /** A website-style POST (CSRF header, JSON body). @param {string} path @param {unknown} [body] @param {Record<string, string>} [headers] */
    post: (path, body, headers = {}) =>
      fetch(base + path, {
        method: 'POST',
        headers: { ...CSRF, 'Content-Type': 'application/json', ...headers },
        body: body === undefined ? undefined : JSON.stringify(body),
      }),
    /** @param {number} [port] another port of the mock (after device.moveTo) */
    async connect(port = devicePort) {
      const res = await fetch(`${base}/gateway/connect`, {
        method: 'POST',
        headers: { ...CSRF, 'Content-Type': 'application/json' },
        body: JSON.stringify({ host: `127.0.0.1:${port}` }),
      });
      if (!res.ok) throw new Error(`connect failed: ${res.status} ${await res.text()}`);
      return res.json();
    },
    /** @param {Record<string, string>} [headers] */
    openSocket(headers = {}) {
      return new WebSocket(`ws://127.0.0.1:${port}/device/ws`, { headers });
    },
    /** Stops the website server; the mock device too unless keepDevice. @param {{ keepDevice?: boolean }} [opts] */
    async close(opts = {}) {
      stack.close();
      await new Promise((resolve) => server.close(() => resolve(undefined)));
      server.closeAllConnections();
      if (!opts.keepDevice) await device.close();
      if (ownGemini) await gemini.close();
    },
  };
}

/**
 * Collects a socket's messages; resolves `next(predicate)` when one matches.
 * @param {WebSocket} ws
 */
export function messages(ws) {
  /** @type {any[]} */
  const seen = [];
  /** @type {{ test: (m: any) => boolean, resolve: (m: any) => void }[]} */
  const waiting = [];
  ws.on('message', (data) => {
    const msg = JSON.parse(data.toString());
    seen.push(msg);
    for (const w of [...waiting]) {
      if (w.test(msg)) {
        waiting.splice(waiting.indexOf(w), 1);
        w.resolve(msg);
      }
    }
  });
  return {
    seen,
    /** @param {(m: any) => boolean} test @param {number} [timeoutMs] */
    next(test, timeoutMs = 3000) {
      const found = seen.find(test);
      if (found) return Promise.resolve(found);
      return new Promise((resolve, reject) => {
        const timer = setTimeout(() => reject(new Error('timed out waiting for a message')), timeoutMs);
        waiting.push({ test, resolve: (m) => (clearTimeout(timer), resolve(m)) });
      });
    },
  };
}

/** @param {WebSocket} ws @returns {Promise<{ code: number, reason: string }>} */
export function closed(ws) {
  return new Promise((resolve) => ws.on('close', (code, reason) => resolve({ code, reason: reason.toString() })));
}

/** @param {WebSocket} ws */
export function opened(ws) {
  return new Promise((resolve, reject) => {
    ws.on('open', resolve);
    ws.on('error', reject);
  });
}

/** Polls `check` until it returns a truthy value. @template T @param {() => T | Promise<T>} check @param {number} [timeoutMs] @returns {Promise<T>} */
export async function eventually(check, timeoutMs = 4000) {
  const end = Date.now() + timeoutMs;
  for (;;) {
    const value = await check();
    if (value) return value;
    if (Date.now() > end) throw new Error('condition not met in time');
    await new Promise((r) => setTimeout(r, 25));
  }
}
