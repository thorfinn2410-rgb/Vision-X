// @ts-check
// The Companion ↔ firmware contract.
// 1. Companion → firmware: test/fixtures/contract/display_requests.json must
//    equal what scripts/contract-fixtures.mjs generates from the real OLED
//    layout and delivery code, and a real delivery (gateway → mock glasses)
//    must send exactly those builders' bodies.
// 2. firmware → Companion: every device fixture the firmware's native test
//    wrote (copied by scripts/contract-sync.mjs) goes through the
//    Companion's real parsers (see the second part below).

import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import { afterEach, describe, expect, it } from 'vitest';
import { WebSocketServer } from 'ws';
import { DEVICE_WINDOW_PAGES, FIXTURE, displayRequestCases, displayRequestsJson } from '../scripts/contract-fixtures.mjs';
import { DEVICE_DIR, compareContract, syncContract } from '../scripts/contract-sync.mjs';
import { answerDisplayMs, answerLayout, deviceErrorCode, firstWindow, requestedWindow, windowBody } from '../server/ai/jobs.js';
import { DEFAULT_SETTINGS } from '../server/background/store.js';
import { parseInfo } from '../server/device/gateway.js';
import { pickStatus } from '../server/device/session.js';
import { eventually, startStack } from './helpers.js';

/** @type {Array<Awaited<ReturnType<typeof startStack>>>} */
let stacks = [];
afterEach(async () => {
  for (const s of stacks.reverse()) await s.close().catch(() => {});
  stacks = [];
});

describe('contract: display requests (Companion → firmware)', () => {
  it('the committed fixture equals the generator’s current output (regenerate with node scripts/contract-fixtures.mjs)', () => {
    expect(fs.readFileSync(FIXTURE, 'utf8')).toBe(displayRequestsJson());
  });

  it('covers the agreed cases, each self-consistent', () => {
    const cases = displayRequestCases();
    expect(cases.map((c) => c.name)).toEqual([
      'summary-padded-then-answer',
      'website-job-no-request-id',
      'long-answer-first-window',
      'long-answer-middle-window',
      'long-answer-last-window',
      'long-answer-last-page',
      'long-answer-scroll-back',
      'word-longer-than-a-line',
      'non-ascii-folded',
      'exactly-full-7-page-window',
      'already-analysing',
      'no-answer-received',
      'error-key-rejected',
      'error-wrapping-to-two-lines',
    ]);
    for (const c of cases) {
      expect(Buffer.byteLength(c.body.text), c.name).toBeLessThanOrEqual(480);
      expect(c.body.text, c.name).toMatch(/^[\x20-\x7e\n]*$/); // folded to the device font
      if ('answerId' in c.body) {
        expect(c.expect.lines, c.name).toEqual(c.body.text.split('\n'));
        expect(c.expect.pages, c.name).toBeLessThanOrEqual(DEVICE_WINDOW_PAGES);
      }
    }
    const full = cases.find((c) => c.name === 'exactly-full-7-page-window');
    expect(full?.expect).toMatchObject({ pages: 7 });
    expect(full?.expect.lines).toHaveLength(21);
  });

  it('a real glasses job sends the first window exactly as the builders make it', async () => {
    const s = await startStack({ library: { backoffMs: [50, 50, 50, 50, 50] }, mock: { photos: 1, videos: 0 } });
    stacks.push(s);
    await s.connect();
    expect((await s.post('/gateway/background', { enabled: true }, s.auth)).status).toBe(200);
    await eventually(() => s.session.state === 'live');
    await eventually(() => s.library.list().items.some((i) => i.status === 'synced'), 8000);
    s.device.longPress();
    await eventually(() => s.jobs.list().jobs[0]?.state === 'done', 8000);
    const job = /** @type {import('../server/ai/jobs.js').Job} */ (s.jobs.get(s.jobs.list().jobs[0].id));
    const sent = s.device.state.displayRequests.at(-1);
    expect(s.gateway.info?.displayWindowPages).toBe(DEVICE_WINDOW_PAGES); // the mock reports what the firmware reports
    const layout = answerLayout(job);
    expect(sent).toEqual(windowBody(/** @type {number} */ (job.delivery.answerId), firstWindow(layout, DEVICE_WINDOW_PAGES), answerDisplayMs(DEFAULT_SETTINGS.displayMs, layout.totalPages), job.requestId));
  });
});

describe('contract-sync', () => {
  /** A fake firmware tree in a temp folder. @param {Record<string, unknown>} files @param {string | null} companionCopy */
  function firmwareTree(files, companionCopy) {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-contract-'));
    const dev = path.join(root, 'test/contract/device');
    fs.mkdirSync(dev, { recursive: true });
    for (const [name, value] of Object.entries(files)) fs.writeFileSync(path.join(dev, name), JSON.stringify(value));
    if (companionCopy !== null) {
      fs.mkdirSync(path.join(root, 'test/contract/companion'), { recursive: true });
      fs.writeFileSync(path.join(root, 'test/contract/companion/display_requests.json'), companionCopy);
    }
    return root;
  }

  it('copies the device fixtures, then reports differences in both directions', () => {
    const manifest = [
      { file: 'info.json', kind: 'http', route: 'GET /api/info', notes: '' },
      { file: 'capture_complete.json', kind: 'ws-event', event: 'CAPTURE_COMPLETE', notes: '' },
    ];
    const fw = firmwareTree({ 'MANIFEST.json': manifest, 'info.json': { apiVersion: 2 }, 'capture_complete.json': { event: 'CAPTURE_COMPLETE' } }, displayRequestsJson());
    const ours = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-contract-ours-'));
    fs.writeFileSync(path.join(ours, 'old.json'), '{}');
    try {
      const first = compareContract({ firmware: fw, deviceDir: ours });
      expect(first).toMatchObject({ problems: [], added: ['MANIFEST.json', 'capture_complete.json', 'info.json'], removed: ['old.json'], displayCopy: 'same' });
      syncContract(fw, ours);
      expect(compareContract({ firmware: fw, deviceDir: ours })).toMatchObject({ problems: [], added: [], changed: [], removed: [] });
      fs.writeFileSync(path.join(fw, 'test/contract/device/info.json'), JSON.stringify({ apiVersion: 3 }));
      fs.writeFileSync(path.join(fw, 'test/contract/companion/display_requests.json'), '[]\n');
      const drift = compareContract({ firmware: fw, deviceDir: ours });
      expect(drift).toMatchObject({ changed: ['info.json'], displayCopy: 'different' });
      fs.writeFileSync(path.join(fw, 'test/contract/device/extra.json'), '{}');
      expect(compareContract({ firmware: fw, deviceDir: ours }).problems).toEqual(['extra.json is not in MANIFEST.json']);
    } finally {
      fs.rmSync(fw, { recursive: true, force: true });
      fs.rmSync(ours, { recursive: true, force: true });
    }
  });

  it('says so when the firmware has no fixtures yet', () => {
    const fw = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-contract-empty-'));
    try {
      const r = compareContract({ firmware: fw, deviceDir: path.join(fw, 'none') });
      expect(r.problems[0]).toMatch(/^no firmware fixtures/);
      expect(r.displayCopy).toBe('missing');
    } finally {
      fs.rmSync(fw, { recursive: true, force: true });
    }
  });
});

// ---- 2. firmware → Companion ---------------------------------------------------------

/** @type {Array<{ file: string, kind: 'http' | 'ws-event' | 'ble', route?: string, event?: string, notes: string }>} */
const MANIFEST = fs.existsSync(path.join(DEVICE_DIR, 'MANIFEST.json')) ? JSON.parse(fs.readFileSync(path.join(DEVICE_DIR, 'MANIFEST.json'), 'utf8')) : [];
/** @param {string} file @returns {any} */
const fixture = (file) => JSON.parse(fs.readFileSync(path.join(DEVICE_DIR, file), 'utf8'));
const CODE = 'ABCD2345EFGH6789JKLMNPQR';

/**
 * The glasses as the firmware's own native test recorded them: every answer
 * and event below is a fixture file, byte for byte. Only the routing (which
 * fixture answers which request) is written here.
 */
async function fixtureGlasses() {
  /** @type {Array<{ method: string, path: string, body: any }>} */
  const requests = [];
  /** @type {any[]} */
  const displays = [];
  /** @param {http.ServerResponse} res @param {number} status @param {string} file @param {Record<string, string>} [headers] */
  const send = (res, status, file, headers = {}) => {
    const body = fs.readFileSync(path.join(DEVICE_DIR, file));
    res.writeHead(status, { 'Content-Type': 'application/json', 'Content-Length': body.length, ...headers });
    res.end(body);
  };
  const server = http.createServer((req, res) => {
    /** @type {Buffer[]} */
    const chunks = [];
    req.on('data', (c) => chunks.push(c));
    req.on('end', () => {
      const url = new URL(req.url ?? '/', 'http://glasses');
      const text = Buffer.concat(chunks).toString('utf8');
      const body = text ? JSON.parse(text) : null;
      requests.push({ method: req.method ?? '', path: url.pathname + url.search, body });
      const route = `${req.method} ${url.pathname}`;
      if (route === 'GET /api/info') return send(res, 200, 'http_info.json');
      if (route === 'POST /api/pair/show') return send(res, 202, 'http_pair_show.json');
      if (req.headers.authorization !== `Bearer ${CODE}`) return send(res, 401, 'http_error_unauthorized.json', { 'WWW-Authenticate': 'Bearer realm="VisionX"' });
      const q = url.searchParams;
      if (route === 'GET /api/status') return send(res, 200, 'http_status.json');
      if (route === 'GET /api/network') return send(res, 200, 'http_network.json');
      if (route === 'GET /api/photos') {
        if (q.get('after') === '0') return send(res, 200, 'http_photos_after.json');
        if (q.has('after')) {
          // The after=38 page the firmware recorded over Bluetooth (same document).
          const page = JSON.stringify(fixture('ble_photos_after.json').result);
          res.writeHead(200, { 'Content-Type': 'application/json' });
          return res.end(page);
        }
        return send(res, 200, q.get('before') === '38' ? 'http_photos_before.json' : 'http_photos_newest.json');
      }
      if (route === 'GET /api/videos') return send(res, 200, q.has('after') ? 'http_videos_after.json' : 'http_videos_newest.json');
      if (/^GET \/api\/(photos|videos)\/\d+$/.test(route)) return send(res, 404, 'http_error_not_found.json');
      if (route === 'POST /api/display') {
        displays.push(body);
        return send(res, 200, body?.answerId ? 'http_display_window.json' : 'http_display_short.json');
      }
      return send(res, 404, 'http_error_not_found.json');
    });
  });
  const wss = new WebSocketServer({ server, path: '/ws' });
  wss.on('connection', (ws) => {
    ws.on('message', (data) => {
      const t = data.toString();
      if (t === 'ping') return ws.send(JSON.stringify(fixture('ws_pong.json')));
      const msg = JSON.parse(t);
      if (msg.type === 'auth' && msg.token === CODE) return ws.send(JSON.stringify(fixture('ws_device_connected.json')));
      ws.send(JSON.stringify(fixture('ws_auth_failed.json')));
      ws.close();
    });
  });
  await new Promise((resolve) => server.listen(0, '127.0.0.1', () => resolve(undefined)));
  return {
    server,
    token: CODE,
    requests,
    displays,
    /** Sends a fixture event to every event connection. @param {string} file */
    emit(file) {
      const text = fs.readFileSync(path.join(DEVICE_DIR, file), 'utf8');
      for (const c of wss.clients) c.send(text);
    },
    close() {
      for (const c of wss.clients) c.terminate();
      wss.close();
      server.closeAllConnections();
      return new Promise((resolve) => server.close(() => resolve(undefined)));
    },
  };
}

describe.skipIf(MANIFEST.length === 0)('contract: device fixtures (firmware → Companion)', () => {
  it('every manifest entry has its file, and every Companion-relied event is one the firmware sends', () => {
    for (const m of MANIFEST) expect(fs.existsSync(path.join(DEVICE_DIR, m.file)), m.file).toBe(true);
    const events = new Set(MANIFEST.filter((m) => m.kind === 'ws-event').map((m) => m.event));
    // server/device/session.js, server/library/library.js, server/ai/jobs.js and the website's STATUS_EVENTS
    for (const e of ['DEVICE_CONNECTED', 'AUTH_FAILED', 'PONG', 'CAPTURE_COMPLETE', 'CAPTURE_FAILED', 'STORAGE_ERROR', 'VIDEO_STARTED', 'VIDEO_COMPLETE', 'VIDEO_FAILED', 'DISPLAY_UPDATE', 'WIFI_CONNECTED', 'WIFI_DISCONNECTED', 'ANALYZE_MEDIA', 'DISPLAY_PAGE_REQUEST']) {
      expect(events.has(e), e).toBe(true);
    }
    for (const m of MANIFEST.filter((x) => x.kind === 'ws-event')) {
      const e = fixture(m.file);
      // AUTH_FAILED and PONG are bare ({"event": ...}); the Companion reads only `event` from them.
      const bare = m.event === 'AUTH_FAILED' || m.event === 'PONG';
      expect(e, m.file).toMatchObject(bare ? { event: m.event } : { event: m.event, timeMs: expect.any(Number), source: expect.stringMatching(/^(device|touch|encoder|dashboard|phone)$/) });
    }
  });

  it('GET /api/info: parsed as protocol v2 with the 7-page window and the features sync needs', () => {
    const info = parseInfo(fixture('http_info.json'));
    expect(info).toMatchObject({ apiVersion: 2, mode: 'v2', warning: null, deviceId: 'vx-0123456789ab', cardId: '0011223344556677', bootId: '9f8e7d6c', displayWindowPages: 7, time: { valid: true, epochMs: 1765600000250 } });
    expect(info.features).toEqual(expect.arrayContaining(['range', 'crc32', 'after', 'analysisGuard']));
    const early = parseInfo(fixture('http_info_before_snapshot.json'));
    expect(early).toMatchObject({ mode: 'v2', deviceId: 'vx-0123456789ab', cardId: null, bootId: null, pairingCodeExists: false, time: { valid: false, epochMs: null } });
    expect(parseInfo(fixture('ble_info.json').result)).toMatchObject({ mode: 'v2', deviceId: 'vx-0123456789ab', displayWindowPages: 7 });
  });

  it('GET /api/status: the overview snapshot reads every field it shows, and unknowns stay null', () => {
    const st = pickStatus(fixture('http_status.json'));
    expect(st).toMatchObject({ apiVersion: 2, state: 'Idle', firmware: '1.5.0', bootId: '9f8e7d6c', lastPhotoId: 40, lastVideoId: 5, recording: { active: false } });
    expect(st.storage).toMatchObject({ cardId: '0011223344556677', freeBytes: 30700000000, metadataReady: true });
    expect(st.display).toMatchObject({ answer: { id: 3, page: 9, pages: 35 } });
    expect(st.diagnostics).toMatchObject({ loopStallThresholdMs: 200, internalHeapFreeBytes: 141000 });
    expect(st.wifi).toMatchObject({ connected: true, ssid: 'HomeNet' });
    expect(st.errors).toMatchObject({ errors: 1, recent: [{ codeName: 'CaptureFailed' }] });
    const unknown = pickStatus(fixture('http_status_unknowns.json'));
    expect(unknown.state).toEqual(expect.any(String));
    expect(unknown.storage?.cardId ?? null).toBeNull();
    expect(unknown.time).toMatchObject({ valid: false });
    expect(pickStatus(fixture('ble_status.json').result)).toMatchObject({ apiVersion: 2, bootId: '9f8e7d6c' });
  });

  it('error bodies: every recorded error carries the code the Companion branches on', () => {
    const errors = MANIFEST.filter((m) => m.kind === 'http' && m.file.startsWith('http_error_'));
    expect(errors.length).toBeGreaterThan(10);
    for (const m of errors) {
      const raw = fs.readFileSync(path.join(DEVICE_DIR, m.file));
      const body = JSON.parse(raw.toString('utf8'));
      expect(body.error, m.file).toMatchObject({ code: expect.stringMatching(/^[A-Za-z]+$/), message: expect.any(String) });
      expect(deviceErrorCode(raw), m.file).toBe(body.error.code);
    }
    // The codes the Companion acts on (sendWindow, pairing, sync) exist as recorded.
    expect(fixture('http_error_busy.json').error.code).toBe('Busy');
    expect(fixture('http_error_error_screen_active.json').error.code).toBe('ErrorScreenActive');
    expect(fixture('http_error_not_paired.json').error.code).toBe('NotPaired');
    expect(fixture('http_error_too_many_attempts.json').error.code).toBe('TooManyAttempts');
    expect(fixture('http_error_unauthorized.json').error.code).toBe('Unauthorized');
    expect(fixture('http_error_range_not_satisfiable.json').error.code).toBe('RangeNotSatisfiable');
  });

  it('the mock device answers POST /api/display exactly as the firmware recorded (pages counts paged pages only)', async () => {
    const { createMockDevice } = await import('../mock/mockDevice.js');
    const device = createMockDevice();
    const port = await device.listen();
    try {
      const show = async (/** @type {unknown} */ body) =>
        (await fetch(`http://127.0.0.1:${port}/api/display`, { method: 'POST', headers: { Authorization: `Bearer ${device.token}`, 'Content-Type': 'application/json' }, body: JSON.stringify(body) })).json();
      expect(await show({ text: 'Hello' })).toEqual(fixture('http_display_short.json'));
      const window = Array.from({ length: 9 }, (_, i) => `Line ${i + 1}`).join('\n');
      expect(await show({ text: window, answerId: 1, totalPages: 3, firstPage: 0, page: 0, manual: true, requestId: 7 })).toEqual(fixture('http_display_window.json'));
      expect(await show({ text: '' })).toEqual(fixture('http_display_cleared.json'));
    } finally {
      await device.close();
    }
  });

  it('the real gateway against the recorded glasses: pairing, events, listing, status, analysis requests and paging', async () => {
    const glasses = await fixtureGlasses();
    const s = await startStack({ device: /** @type {any} */ (glasses), library: { backoffMs: [20, 20, 20, 20, 20] } });
    stacks.push(s);
    await s.connect();
    expect(s.gateway.info).toMatchObject({ mode: 'v2', deviceId: 'vx-0123456789ab', displayWindowPages: 7 });

    // pair/show (202 http_pair_show.json) through the gateway route the website calls.
    const shown = await s.post('/gateway/pair/request', {});
    expect(shown.status).toBe(202);
    expect(await shown.json()).toMatchObject({ shown: true, shownForMs: 60000 });

    // Pairing and the event connection: DEVICE_CONNECTED (ws_device_connected.json) makes the session live.
    expect((await s.post('/gateway/background', { enabled: true }, s.auth)).status).toBe(200);
    await eventually(() => s.session.state === 'live', 4000);
    await eventually(() => s.session.statusCache !== null, 4000);
    expect(s.session.statusCache?.data).toMatchObject({ state: 'Idle', bootId: '9f8e7d6c', storage: { cardId: '0011223344556677' } });

    // Listing (after= and before= pages): every v2 item field the library verifies with.
    await eventually(() => s.library.list().items.filter((i) => i.kind === 'photo').length === 4 && s.library.list().items.some((i) => i.name === 'VID_000005.avi'), 6000);
    const byName = (/** @type {string} */ n) => s.library.list().items.find((i) => i.name === n);
    expect(byName('IMG_000040.jpg')).toMatchObject({ glassesId: 'vx-0123456789ab', cardId: '0011223344556677', deviceId: 40, sizeBytes: 48211, crc32: '1a2b3c4d', crcOffset: 0, capturedAt: 1765599990000, timeValid: true });
    expect(byName('IMG_000039.jpg')).toMatchObject({ crc32: '5e6f7081', crcOffset: 0, capturedAt: null, timeValid: false });
    expect(byName('IMG_000038.jpg')).toMatchObject({ crc32: null, crcOffset: null });
    expect(byName('VID_000005.avi')).toMatchObject({ crc32: '0a0b0c0d', crcOffset: 224, capturedAt: 1765599930000, video: { durationMs: 10012, frames: 78, width: 320, height: 240 } });
    expect(glasses.requests.some((r) => /^\/api\/photos\?limit=\d+&before=38$/.test(r.path))).toBe(true); // the full listing pages on with before=
    await s.library.reconcile({ fresh: true }); // later checks list only what is new, with after=
    expect(glasses.requests.some((r) => /^\/api\/photos\?after=40&limit=\d+$/.test(r.path))).toBe(true);

    // CAPTURE_COMPLETE, VIDEO_STARTED / VIDEO_COMPLETE as recorded.
    glasses.emit('ws_capture_complete.json');
    await eventually(() => byName('IMG_000041.jpg') !== undefined, 3000);
    expect(byName('IMG_000041.jpg')).toMatchObject({ deviceId: 41, sizeBytes: 49876, crc32: 'cbf43926', crcOffset: 0, capturedAt: 1765599995000, timeValid: true });
    glasses.emit('ws_video_started.json');
    await eventually(() => s.session.recording === true, 3000);
    glasses.emit('ws_video_complete.json');
    await eventually(() => s.session.recording === false, 3000);

    // ANALYZE_MEDIA: deduped by deviceId:bootId:requestId, answered with its requestId.
    glasses.emit('ws_analyze_media.json');
    await eventually(() => s.jobs.list().jobs.some((j) => j.requestId === 8 && ['done', 'failed', 'deliveryFailed'].includes(j.state)), 8000);
    const job = /** @type {import('../server/ai/jobs.js').Job} */ (s.jobs.get(/** @type {any} */ (s.jobs.list().jobs.find((j) => j.requestId === 8)).id));
    expect(job).toMatchObject({ trigger: 'glasses', requestId: 8, dedupeKey: 'vx-0123456789ab:9f8e7d6c:8' });
    await eventually(() => glasses.displays.some((d) => d.requestId === 8), 3000);

    // DISPLAY_PAGE_REQUEST (answer 3, page 14, forward; then back): the window the builders make.
    const layout = answerLayout({ summary: 'A long answer.', answer: 'Every word here is part of a long answer that pages. '.repeat(40) });
    expect(layout.totalPages).toBeGreaterThan(21);
    s.jobs.remember(3, { layout, requestId: null, windowPages: 7 });
    const before = glasses.displays.length;
    glasses.emit('ws_display_page_request.json');
    await eventually(() => glasses.displays.length > before, 3000);
    const forward = fixture('ws_display_page_request.json');
    expect(glasses.displays.at(-1)).toEqual(windowBody(3, requestedWindow(layout, forward.page, forward.direction, 7), answerDisplayMs(DEFAULT_SETTINGS.displayMs, layout.totalPages), null));
    glasses.emit('ws_display_page_request_back.json');
    await eventually(() => glasses.displays.length > before + 1, 3000);
    const back = fixture('ws_display_page_request_back.json');
    expect(back.direction).toBe(-1);
    expect(glasses.displays.at(-1)).toEqual(windowBody(back.answerId, requestedWindow(layout, back.page, back.direction, 7), answerDisplayMs(DEFAULT_SETTINGS.displayMs, layout.totalPages), null));
  });
});
