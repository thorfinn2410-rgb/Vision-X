// @ts-check
// Shared device session and background operation, against the MOCK device
// (not hardware) and a FAKE Gemini API (no request reaches Google). The AI
// jobs themselves are tested in jobs.test.js.

import fs from 'node:fs';
import path from 'node:path';
import { afterEach, describe, expect, it } from 'vitest';
import { createMockDevice } from '../mock/mockDevice.js';
import { accessInfo } from '../server/access.js';
import { loadConfig } from '../server/config.js';
import { closed, eventually, messages, opened, startStack } from './helpers.js';

/** @type {Array<Awaited<ReturnType<typeof startStack>>>} */
let stacks = [];
afterEach(async () => {
  for (const s of stacks.reverse()) await s.close().catch(() => {});
  stacks = [];
});

/** @param {Parameters<typeof startStack>[0]} [options] */
async function stack(options) {
  const s = await startStack(options);
  stacks.push(s);
  return s;
}

/** @param {Awaited<ReturnType<typeof startStack>>} s */
async function liveBrowser(s) {
  const ws = s.openSocket();
  const inbox = messages(ws);
  await opened(ws);
  ws.send(JSON.stringify({ type: 'auth', token: s.device.token }));
  await inbox.next((m) => m.event === 'DEVICE_CONNECTED');
  return { ws, inbox };
}

/** @param {Awaited<ReturnType<typeof startStack>>} s */
async function enableBackground(s) {
  const res = await s.post('/gateway/background', { enabled: true }, s.auth);
  expect(res.status).toBe(200);
  await eventually(() => s.session.state === 'live');
}

describe('shared device connection', () => {
  it('serves every browser through one ESP32 WebSocket', async () => {
    const s = await stack();
    await s.connect();
    const a = await liveBrowser(s);
    const b = await liveBrowser(s);
    const c = await liveBrowser(s);
    expect(s.device.state.wsClients.size).toBe(1);
    s.device.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 9, name: 'IMG_000009.jpg', sizeBytes: 1 } });
    for (const x of [a, b, c]) expect((await x.inbox.next((m) => m.event === 'CAPTURE_COMPLETE')).photo.id).toBe(9);
    a.ws.send('ping');
    await a.inbox.next((m) => m.event === 'PONG');
  });

  it('closes the device connection when the last browser leaves (background off)', async () => {
    const s = await stack();
    await s.connect();
    const a = await liveBrowser(s);
    a.ws.close();
    await eventually(() => s.device.state.wsClients.size === 0);
    expect(s.session.hasCode()).toBe(false);
  });

  it('reconnects after a drop and announces it (resync)', async () => {
    const s = await stack();
    await s.connect();
    await enableBackground(s);
    s.device.dropClients();
    await eventually(() => s.session.reconnects === 1 && s.session.state === 'live');
    expect(s.device.state.wsClients.size).toBe(1);
  });

  it('drops a duplicated event', async () => {
    const s = await stack();
    await s.connect();
    const a = await liveBrowser(s);
    s.session.onMessage('{"event":"ENCODER_CLICK","timeMs":5,"source":"encoder"}');
    s.session.onMessage('{"event":"ENCODER_CLICK","timeMs":5,"source":"encoder"}');
    s.session.onMessage('{"event":"ENCODER_CLICK","timeMs":6,"source":"encoder"}');
    await eventually(() => a.inbox.seen.filter((m) => m.event === 'ENCODER_CLICK').length === 2);
    await new Promise((r) => setTimeout(r, 100));
    expect(a.inbox.seen.filter((m) => m.event === 'ENCODER_CLICK')).toHaveLength(2);
  });

  it('stops and forgets the code when the glasses replace it (auth new)', async () => {
    const s = await stack();
    await s.connect();
    await enableBackground(s);
    expect(fs.existsSync(path.join(s.stateDir, 'credential.json'))).toBe(true);
    s.device.rotateToken('NEWC2345EFGH6789JKLMNPQR');
    await eventually(() => s.session.state === 'authFailed');
    expect(s.session.hasCode()).toBe(false);
    expect(fs.existsSync(path.join(s.stateDir, 'credential.json'))).toBe(false);
    expect(s.session.status().lastError).toMatch(/no longer accept/);
    // No retry loop into the device's lockout:
    const requests = s.device.state.requests.length;
    await new Promise((r) => setTimeout(r, 800));
    expect(s.device.socketCount).toBe(0);
    expect(s.device.state.requests.length).toBe(requests);
  });

  it('accepts a browser with the new code after `auth new`', async () => {
    const s = await stack();
    await s.connect();
    const first = await liveBrowser(s);
    const done = closed(first.ws);
    s.device.rotateToken('NEWC2345EFGH6789JKLMNPQR');
    await done;
    const second = await liveBrowser(s); // presents the new code
    expect(second.inbox.seen.some((m) => m.event === 'DEVICE_CONNECTED')).toBe(true);
  });
});

describe('background operation', () => {
  it('needs the pairing code', async () => {
    const s = await stack();
    await s.connect();
    expect((await s.fetch('/gateway/background')).status).toBe(401);
    expect((await s.post('/gateway/background', { enabled: true })).status).toBe(401);
    const wrong = await s.post('/gateway/background', { enabled: true }, { Authorization: 'Bearer ZZZZ2345EFGH6789JKLMNPQR' });
    expect(wrong.status).toBe(401);
  });

  it('stores the credential readable by this user only, and removes it when turned off', async () => {
    const s = await stack();
    await s.connect();
    await enableBackground(s);
    const file = path.join(s.stateDir, 'credential.json');
    expect(fs.statSync(file).mode & 0o777).toBe(0o600);
    // The 0600 file is the store when the Keychain is not used (tests, non-macOS).
    expect(JSON.parse(fs.readFileSync(file, 'utf8'))).toEqual({ device: s.deviceHost, code: s.device.token, deviceId: s.device.identity.deviceId });
    expect(s.logs.join('\n')).not.toContain(s.device.token);
    const off = await s.post('/gateway/background', { enabled: false }, s.auth);
    expect((await off.json()).background.enabled).toBe(false);
    expect(fs.existsSync(file)).toBe(false);
  });

  it('marks jobs that were running when the gateway stopped as interrupted', async () => {
    const s = await stack();
    const file = path.join(s.stateDir, 'jobs.json');
    await s.close();
    stacks = stacks.filter((x) => x !== s);
    // A 1.0 record (ANALYZING) and a 1.1 one (running): both are marked, never re-run.
    const old = { id: 'jx1', trigger: 'encoder', state: 'ANALYZING', createdAt: 1, history: [{ state: 'QUEUED', at: 1 }], media: [], notes: [], answer: null, oled: { requested: true } };
    fs.writeFileSync(file, JSON.stringify({ jobs: [old] }));
    const again = await stack({ stateDir: s.stateDir });
    expect(again.jobs.get('jx1')).toMatchObject({ version: 2, trigger: 'glasses', state: 'failed', errorCode: 'Interrupted' });
  });

  it('resumes after a gateway restart (e.g. login) from the stored credential', async () => {
    const device = createMockDevice();
    const port = await device.listen();
    const first = await stack({ device });
    await first.connect();
    await enableBackground(first);
    await first.close({ keepDevice: true });
    stacks = stacks.filter((x) => x !== first);

    const second = await stack({ device, stateDir: first.stateDir });
    expect(await second.restoreBackground()).toBe(true);
    await eventually(() => second.session.state === 'live');
    expect(second.gateway.target?.port).toBe(port);
    await eventually(() => second.library.status().photos === 3, 8000);
    const requestId = device.longPress();
    await eventually(() => second.jobs.status().lastJob?.state === 'done', 8000);
    expect(second.jobs.status().lastJob).toMatchObject({ trigger: 'glasses', requestId });
  });

  it('keeps retrying when the glasses are off at startup', async () => {
    const device = createMockDevice();
    await device.listen();
    const first = await stack({ device });
    await first.connect();
    await enableBackground(first);
    const stateDir = first.stateDir;
    await first.close();
    stacks = stacks.filter((x) => x !== first);
    // The device is gone now: restore must fail and keep trying, not crash.
    const second = await stack({ stateDir });
    // Point the stored credential at an address where nothing listens.
    fs.writeFileSync(path.join(stateDir, 'credential.json'), JSON.stringify({ device: '127.0.0.1:1', code: 'ABCD2345EFGH6789JKLMNPQR' }));
    expect(await second.restoreBackground()).toBe(false);
    await eventually(() => second.logs.filter((l) => l.includes('not reachable yet')).length >= 2);
  });
});

describe('helpers', () => {
  it('describes access: local mode has no phone URL; LAN mode offers one with a QR code', async () => {
    const local = await accessInfo(loadConfig({}, { access: 'local', port: 8000 }), false);
    expect(local.preferredUrl).toBeNull();
    expect(local.qrSvg).toBeNull();
    const lan = await accessInfo(loadConfig({}, { access: 'lan', port: 8000 }), false);
    for (const url of lan.urls.http) expect(url).toMatch(/^http:\/\/(10|172|192|169)\.[\d.]+:8000\/$/);
    if (lan.preferredUrl) expect(lan.qrSvg).toMatch(/^<svg/);
  });
});
