// @ts-check
// HTTPS with the certificate `npm run cert` makes (needs the openssl tool).

import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import https from 'node:https';
import os from 'node:os';
import path from 'node:path';
import { afterAll, beforeAll, describe, expect, it } from 'vitest';
import { memoryStore } from '../server/ai/credentials.js';
import { createServer } from '../server/app.js';
import { loadConfig } from '../server/config.js';

let haveOpenssl = true;
try {
  execFileSync('openssl', ['version'], { stdio: 'ignore' });
} catch {
  haveOpenssl = false;
}

describe.skipIf(!haveOpenssl)('HTTPS', () => {
  const certDir = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-cert-'));
  /** @type {ReturnType<typeof createServer>} */
  let stack;
  let port = 0;

  beforeAll(async () => {
    execFileSync(process.execPath, ['scripts/make-cert.mjs'], { env: { ...process.env, VISIONX_CERT_DIR: certDir }, stdio: 'ignore' });
    const config = loadConfig({}, { port: 0, certDir, stateDir: fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-state-')) });
    stack = createServer(config, {
      // Never the real Keychain, never Google: an empty in-memory key store and no startup checks.
      ai: { credentials: memoryStore(), startChecks: false },
      pairing: { keychain: null },
      log: () => undefined,
      tls: { key: fs.readFileSync(path.join(certDir, 'server.key')), cert: fs.readFileSync(path.join(certDir, 'server.crt')) },
    });
    const secure = /** @type {import('node:https').Server} */ (stack.secureServer);
    await new Promise((resolve) => secure.listen(0, '127.0.0.1', () => resolve(undefined)));
    port = /** @type {import('node:net').AddressInfo} */ (secure.address()).port;
  });

  afterAll(() => {
    stack?.close();
    stack?.secureServer?.close();
    fs.rmSync(certDir, { recursive: true, force: true });
  });

  /** @param {string} pathname @param {Buffer | undefined} ca */
  function get(pathname, ca) {
    return new Promise((resolve, reject) => {
      https
        .get({ host: '127.0.0.1', port, path: pathname, ca, headers: { Host: `localhost:${port}` }, servername: 'localhost' }, (res) => {
          /** @type {Buffer[]} */
          const parts = [];
          res.on('data', (c) => parts.push(c));
          res.on('end', () => resolve({ status: res.statusCode, type: res.headers['content-type'], body: Buffer.concat(parts) }));
        })
        .on('error', reject);
    });
  }

  it('keeps private keys readable by the owner only', () => {
    expect(fs.statSync(path.join(certDir, 'ca.key')).mode & 0o777).toBe(0o600);
    expect(fs.statSync(path.join(certDir, 'server.key')).mode & 0o777).toBe(0o600);
  });

  it('serves the site to a client that trusts the local CA, and offers the CA certificate', async () => {
    const ca = fs.readFileSync(path.join(certDir, 'ca.crt'));
    const access = /** @type {any} */ (await get('/gateway/access', ca));
    expect(access.status).toBe(200);
    expect(JSON.parse(access.body.toString()).https).toBe(true);
    const crt = /** @type {any} */ (await get('/gateway/ca.crt', ca));
    expect(crt.type).toBe('application/x-x509-ca-cert');
    expect(crt.body.equals(ca)).toBe(true);
  });

  it('is refused by a client that does not trust the local CA', async () => {
    await expect(get('/gateway/access', undefined)).rejects.toThrow(/self[- ]signed|unable to verify|certificate/i);
  });
});
