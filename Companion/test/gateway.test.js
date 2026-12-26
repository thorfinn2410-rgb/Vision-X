// @ts-check
// Gateway integration tests against the MOCK device (not hardware).

import { afterEach, beforeEach, describe, expect, it } from 'vitest';
import { parseTarget, resolveTarget } from '../server/device/target.js';
import { findRoute, sanitizeQuery } from '../server/device/proxy.js';
import { hostAllowed, originAllowed, peerAllowed } from '../server/security.js';
import { closed, CSRF, messages, opened, startStack } from './helpers.js';

describe('device address validation', () => {
  const opts = { allowLoopbackDevice: false, deviceAllowlist: [] };

  it('accepts private IPv4 addresses and http:// prefixes', async () => {
    expect(await resolveTarget('192.168.1.23', opts)).toEqual({ label: '192.168.1.23', address: '192.168.1.23', port: 80 });
    expect((await resolveTarget('http://10.0.0.5/', opts)).address).toBe('10.0.0.5');
    expect((await resolveTarget('172.20.1.1', opts)).address).toBe('172.20.1.1');
  });

  it('refuses public and loopback addresses', async () => {
    await expect(resolveTarget('8.8.8.8', opts)).rejects.toMatchObject({ code: 'AddressNotAllowed' });
    await expect(resolveTarget('127.0.0.1', opts)).rejects.toMatchObject({ code: 'AddressNotAllowed' });
    await expect(resolveTarget('172.32.0.1', opts)).rejects.toMatchObject({ code: 'AddressNotAllowed' });
  });

  it('refuses paths, credentials, other ports and other schemes', () => {
    expect(() => parseTarget('192.168.1.2/api', opts)).toThrow();
    expect(() => parseTarget('user@192.168.1.2', opts)).toThrow();
    expect(() => parseTarget('192.168.1.2:8080', opts)).toThrow(/port 80/);
    expect(() => parseTarget('https://192.168.1.2', opts)).toThrow();
    expect(() => parseTarget('', opts)).toThrow();
  });

  it('resolves .local names and checks the resolved address', async () => {
    const lan = async () => '192.168.4.20';
    const wan = async () => '93.184.216.34';
    expect(await resolveTarget('visionx.local', opts, lan)).toEqual({ label: 'visionx.local', address: '192.168.4.20', port: 80 });
    await expect(resolveTarget('visionx.local', opts, wan)).rejects.toMatchObject({ code: 'AddressNotAllowed' });
    await expect(resolveTarget('example.com', opts, lan)).rejects.toMatchObject({ code: 'AddressNotAllowed' });
    await expect(
      resolveTarget('visionx.local', opts, async () => {
        throw new Error('ENOTFOUND');
      }),
    ).rejects.toMatchObject({ code: 'NameNotFound' });
  });
});

describe('route allowlist', () => {
  it('forwards only firmware 1.2 endpoints with their methods', () => {
    expect(findRoute('GET', '/api/status')).toBeTruthy();
    expect(findRoute('GET', '/api/photos/37')).toBeTruthy();
    expect(findRoute('POST', '/api/display/bitmap')).toBeTruthy();
    expect(findRoute('POST', '/api/status')).toBeUndefined();
    expect(findRoute('GET', '/api/photos/0')).toBeUndefined();
    expect(findRoute('GET', '/api/photos/../setup')).toBeUndefined();
    expect(findRoute('POST', '/api/setup/networks')).toBeUndefined();
    expect(findRoute('GET', '/setup')).toBeUndefined();
  });

  it('rebuilds the query from allowed numeric keys', () => {
    const route = /** @type {any} */ (findRoute('GET', '/api/photos'));
    expect(sanitizeQuery(route, new URLSearchParams('before=30&limit=12&evil=1'))).toBe('?before=30&limit=12');
    expect(sanitizeQuery(route, new URLSearchParams('limit=1%26x'))).toBeNull();
  });
});

describe('host and origin checks', () => {
  it('allows only this computer’s names and addresses (DNS rebinding)', () => {
    const policy = { allowedHosts: [], localNames: () => new Set(['localhost', '::1', '192.168.1.10', 'mylaptop.local']) };
    expect(hostAllowed('localhost:8000', policy)).toBe(true);
    expect(hostAllowed('127.0.0.1:8000', policy)).toBe(true);
    expect(hostAllowed('[::1]:8000', policy)).toBe(true);
    expect(hostAllowed('192.168.1.10:8000', policy)).toBe(true);
    expect(hostAllowed('MyLaptop.local:8443', policy)).toBe(true);
    expect(hostAllowed('192.168.1.99:8000', policy)).toBe(false); // not this computer
    expect(hostAllowed('attacker.example:8000', policy)).toBe(false);
    expect(hostAllowed('companion.lan:8000', { ...policy, allowedHosts: ['companion.lan'] })).toBe(true);
    expect(hostAllowed(undefined, policy)).toBe(false);
    expect(hostAllowed('evil.example\r\nX: y', policy)).toBe(false);
  });

  it('admits LAN peers only in LAN mode and never public addresses', () => {
    expect(peerAllowed('127.0.0.1', false)).toBe(true);
    expect(peerAllowed('::ffff:127.0.0.1', false)).toBe(true);
    expect(peerAllowed('192.168.1.20', false)).toBe(false);
    expect(peerAllowed('192.168.1.20', true)).toBe(true);
    expect(peerAllowed('::ffff:10.0.0.4', true)).toBe(true);
    expect(peerAllowed('172.31.0.1', true)).toBe(true);
    expect(peerAllowed('172.32.0.1', true)).toBe(false);
    expect(peerAllowed('8.8.8.8', true)).toBe(false);
    expect(peerAllowed('fe80::1', true)).toBe(true);
    expect(peerAllowed('fd12:3456::1', true)).toBe(true);
    expect(peerAllowed('2001:db8::1', true)).toBe(false);
    expect(peerAllowed(undefined, true)).toBe(false);
  });

  it('accepts only same-origin Origin headers', () => {
    expect(originAllowed(undefined, 'localhost:8000')).toBe(true);
    expect(originAllowed('http://localhost:8000', 'localhost:8000')).toBe(true);
    expect(originAllowed('http://evil.example', 'localhost:8000')).toBe(false);
  });
});

describe('gateway with the mock device', () => {
  /** @type {Awaited<ReturnType<typeof startStack>>} */
  let s;
  beforeEach(async () => {
    s = await startStack();
  });
  afterEach(async () => {
    await s.close();
  });

  it('reports no device before connecting, and refuses device calls', async () => {
    const state = await (await s.fetch('/gateway/state')).json();
    expect(state.device).toBeNull();
    const res = await s.fetch('/device/api/status', { headers: s.auth });
    expect(res.status).toBe(409);
    expect((await res.json()).error.code).toBe('NotConnected');
  });

  it('connects after identifying the device through /api/info', async () => {
    const body = await s.connect();
    expect(body.info).toMatchObject({
      name: 'VisionX V1',
      apiVersion: 2,
      firmware: '1.5.0-dev',
      authRequired: true,
      pairingCodeExists: true,
      deviceId: 'vx-0a1b2c3d4e5f',
      cardId: '0123456789abcdef',
      displayWindowPages: 7,
      mode: 'v2',
      warning: null,
    });
    expect(body.info.bootId).toMatch(/^[0-9a-f]{8}$/);
    expect(body.info.features).toContain('range');
    const state = await (await s.fetch('/gateway/state')).json();
    expect(state.device.host).toBe(s.deviceHost);
  });

  it('refuses an address that is not a VisionX', async () => {
    const res = await s.fetch('/gateway/connect', {
      method: 'POST',
      headers: { ...CSRF, 'Content-Type': 'application/json' },
      body: JSON.stringify({ host: `127.0.0.1:${s.port}` }), // the website itself
    });
    expect(res.status).toBe(502);
    expect((await res.json()).error.code).toBe('NotVisionX');
  });

  it('reports an unreachable device', async () => {
    const res = await s.fetch('/gateway/connect', {
      method: 'POST',
      headers: { ...CSRF, 'Content-Type': 'application/json' },
      body: JSON.stringify({ host: '127.0.0.1:1' }),
    });
    expect(res.status).toBe(502);
    expect((await res.json()).error.code).toBe('DeviceUnreachable');
  });

  it('forwards the bearer pairing code and passes 401 through', async () => {
    await s.connect();
    const missing = await s.fetch('/device/api/status');
    expect(missing.status).toBe(401);
    expect((await missing.json()).error.code).toBe('Unauthorized');
    const ok = await s.fetch('/device/api/status', { headers: s.auth });
    expect(ok.status).toBe(200);
    const status = await ok.json();
    expect(status.apiVersion).toBe(2);
    expect(s.device.state.requests.at(-1)?.headers.authorization).toBe(s.auth.Authorization);
  });

  it('passes the lockout (429 with Retry-After) through', async () => {
    await s.connect();
    for (let i = 0; i < 5; i++) {
      await s.fetch('/device/api/status', { headers: { Authorization: 'Bearer WRONGWRONGWRONGWRONGWRON' } });
    }
    const res = await s.fetch('/device/api/status', { headers: s.auth });
    expect(res.status).toBe(429);
    expect(res.headers.get('retry-after')).toMatch(/^\d+$/);
  });

  it('never logs the pairing code', async () => {
    await s.connect();
    await s.fetch('/device/api/status', { headers: s.auth });
    expect(s.logs.join('\n')).not.toContain(s.device.token);
  });

  it('streams a photo with its headers, and answers 304 for a matching ETag', async () => {
    await s.connect();
    const res = await s.fetch('/device/api/photos/1', { headers: s.auth });
    expect(res.status).toBe(200);
    expect(res.headers.get('content-type')).toBe('image/jpeg');
    expect(res.headers.get('content-disposition')).toContain('IMG_000001.jpg');
    const bytes = new Uint8Array(await res.arrayBuffer());
    expect([bytes[0], bytes[1]]).toEqual([0xff, 0xd8]);
    const etag = res.headers.get('etag') ?? '';
    const again = await s.fetch('/device/api/photos/1', { headers: { ...s.auth, 'If-None-Match': etag } });
    expect(again.status).toBe(304);
  });

  it('forwards list paging and refuses bad query values', async () => {
    await s.connect();
    const res = await s.fetch('/device/api/photos?before=3&limit=1', { headers: s.auth });
    const list = await res.json();
    expect(list.photos.map((/** @type {any} */ p) => p.id)).toEqual([2]);
    expect(list.more).toBe(true);
    const bad = await s.fetch('/device/api/photos?limit=abc', { headers: s.auth });
    expect(bad.status).toBe(400);
  });

  it('forwards bitmap pages byte for byte', async () => {
    await s.connect();
    const pages = new Uint8Array(2048);
    for (let i = 0; i < pages.length; i++) pages[i] = (i * 7) & 0xff;
    const res = await s.fetch('/device/api/display/bitmap?pages=2&durationMs=5000', {
      method: 'POST',
      headers: { ...CSRF, ...s.auth, 'Content-Type': 'application/octet-stream' },
      body: pages,
    });
    expect(res.status).toBe(200);
    expect(await res.json()).toEqual({ ok: true, pages: 2 });
    expect(new Uint8Array(/** @type {Buffer} */ (s.device.state.lastBitmap))).toEqual(pages);
    expect(s.device.state.requests.at(-1)?.path).toBe('/api/display/bitmap?pages=2&durationMs=5000');
  });

  it('refuses JSON bodies over the firmware’s 1.5 KB limit', async () => {
    await s.connect();
    const res = await s.fetch('/device/api/display', {
      method: 'POST',
      headers: { ...CSRF, ...s.auth, 'Content-Type': 'application/json' },
      body: JSON.stringify({ text: 'x'.repeat(2000) }),
    });
    expect(res.status).toBe(413);
  });

  it('refuses endpoints outside the allowlist', async () => {
    await s.connect();
    const res = await s.fetch('/device/api/setup/state', { headers: s.auth });
    expect(res.status).toBe(404);
    expect((await res.json()).error.code).toBe('NotProxied');
  });

  it('refuses POSTs without the X-VisionX-Request header (CSRF)', async () => {
    const res = await s.fetch('/gateway/connect', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ host: s.deviceHost }),
    });
    expect(res.status).toBe(403);
    expect((await res.json()).error.code).toBe('MissingRequestHeader');
  });

  it('refuses cross-site POSTs and foreign Host headers', async () => {
    const cross = await s.fetch('/gateway/connect', {
      method: 'POST',
      headers: { ...CSRF, 'Content-Type': 'application/json', Origin: 'http://evil.example' },
      body: JSON.stringify({ host: s.deviceHost }),
    });
    expect(cross.status).toBe(403);
    // fetch() cannot set Host; use node:http.
    const http = await import('node:http');
    const status = await new Promise((resolve) => {
      http.get({ host: '127.0.0.1', port: s.port, path: '/gateway/state', headers: { Host: 'rebind.attacker.example' } }, (res) => {
        res.resume();
        resolve(res.statusCode);
      });
    });
    expect(status).toBe(403);
  });

  it('relays WebSocket auth, DEVICE_CONNECTED, ping/PONG and device events', async () => {
    await s.connect();
    const ws = s.openSocket();
    const inbox = messages(ws);
    await opened(ws);
    ws.send(JSON.stringify({ type: 'auth', token: s.device.token }));
    await inbox.next((m) => m.event === 'DEVICE_CONNECTED');
    ws.send('ping');
    await inbox.next((m) => m.event === 'PONG');
    await s.fetch('/device/api/capture', { method: 'POST', headers: { ...CSRF, ...s.auth } });
    const capture = await inbox.next((m) => m.event === 'CAPTURE_COMPLETE');
    expect(capture.photo.id).toBe(4);
    ws.close();
  });

  it('answers AUTH_FAILED and closes (4401) on a wrong code', async () => {
    await s.connect();
    const ws = s.openSocket();
    const inbox = messages(ws);
    const done = closed(ws);
    await opened(ws);
    ws.send(JSON.stringify({ type: 'auth', token: 'WRONGWRONGWRONGWRONGWRON' }));
    await inbox.next((m) => m.event === 'AUTH_FAILED');
    expect((await done).code).toBe(4401);
  });

  it('closes sockets with 4409 when no device is selected, and 4410 on disconnect', async () => {
    const early = s.openSocket();
    expect((await closed(early)).code).toBe(4409);

    await s.connect();
    const ws = s.openSocket();
    const inbox = messages(ws);
    await opened(ws);
    ws.send(JSON.stringify({ type: 'auth', token: s.device.token }));
    await inbox.next((m) => m.event === 'DEVICE_CONNECTED');
    const done = closed(ws);
    await s.fetch('/gateway/disconnect', { method: 'POST', headers: CSRF });
    expect((await done).code).toBe(4410);
  });

  it('refuses a WebSocket from another site', async () => {
    await s.connect();
    const ws = s.openSocket({ Origin: 'http://evil.example' });
    await expect(opened(ws)).rejects.toThrow(/403/);
  });
});
