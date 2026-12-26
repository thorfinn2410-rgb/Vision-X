// @ts-check
// MOCK DEVICE: development and automated tests only.
//
// A stand-in for the VisionX V1 firmware HTTP/WebSocket API, written from
// ~/Documents/VisionX_V1_Dashboard/API.md, lib/HttpApi/HttpApi.cpp and the
// protocol v2 spec (firmware 1.5.0: deviceId/cardId/bootId, CRC-32 and
// capture time per item, `after=` listing, Range downloads, POST
// /api/pair/show). `apiVersion: 1` switches it back to the 1.2-1.4 API. It is
// not the device: its photos and videos are synthetic test patterns from
// mock/fixtures, and passing tests against it says nothing about the real
// hardware. The website reaches it only when the gateway runs with
// VISIONX_ALLOW_LOOPBACK_DEVICE=1.
//
// Test controls (tests and MOCK_CONTROL=1 only): cut or stall the next
// download after N bytes, corrupt the next transfers of a file, switch the
// API version, change the hostname or the port (a new address).
//
//   npm run mock-device      → http://127.0.0.1:8090, pairing code printed

import { randomBytes } from 'node:crypto';
import { readFileSync } from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import zlib from 'node:zlib';
import { WebSocketServer } from 'ws';
import { foldText, wrapWords } from '../server/oled/text.js';
import { buildAvi } from './avi.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const fixture = (/** @type {string} */ name) => new Uint8Array(readFileSync(path.join(here, 'fixtures', name)));

/** @param {string} code */
export function normalizeCode(code) {
  return code.replace(/-/g, '').toUpperCase();
}

/** The v2 item fields: CRC-32 over [crcOffset, end) and the capture time. @param {{ bytes: Uint8Array, capturedAt?: number | null }} item @param {'photo' | 'video'} kind */
export function itemMeta(item, kind) {
  const crcOffset = kind === 'photo' ? 0 : 224;
  const capturedAt = typeof item.capturedAt === 'number' ? item.capturedAt : null;
  return {
    crc32: zlib.crc32(item.bytes.subarray(Math.min(crcOffset, item.bytes.length))).toString(16).padStart(8, '0'),
    crcOffset,
    capturedAt,
    timeValid: capturedAt !== null,
  };
}

export const MOCK_FEATURES = ['range', 'crc32', 'mediaIndex', 'after', 'analysisGuard'];

/**
 * @param {{ token?: string, photos?: number, videos?: number, eventsBeforeAuthMs?: number, control?: boolean,
 *   apiVersion?: 1 | 2, deviceId?: string, cardId?: string | null, chunkBytes?: number, displayWindowPages?: number }} [options]
 */
export function createMockDevice(options = {}) {
  let token = normalizeCode(options.token ?? 'ABCD2345EFGH6789JKLMNPQR');
  const startedAt = Date.now();
  /** The v2 identity (tests may change it: another card, a reboot, other glasses). */
  const identity = {
    apiVersion: /** @type {1 | 2} */ (options.apiVersion ?? 2),
    deviceId: options.deviceId ?? 'vx-0a1b2c3d4e5f',
    cardId: options.cardId === undefined ? '0123456789abcdef' : options.cardId,
    bootId: randomBytes(4).toString('hex'),
    hostname: 'visionx.local',
    displayWindowPages: options.displayWindowPages ?? 7, // firmware 1.5.0 kApiDisplayWindowPages
  };
  const v2 = () => identity.apiVersion === 2;
  const chunkBytes = options.chunkBytes ?? 1024;
  const photoFiles = [fixture('photo-1.jpg'), fixture('photo-2.jpg'), fixture('photo-3.jpg')];
  const frames = Array.from({ length: 8 }, (_, i) => fixture(`frame-${i}.jpg`));

  /** @type {{ id: number, name: string, bytes: Uint8Array, capturedAt?: number | null }[]} */
  const photos = [];
  for (let i = 1; i <= (options.photos ?? 3); i++) {
    photos.push({ id: i, name: `IMG_${String(i).padStart(6, '0')}.jpg`, bytes: photoFiles[(i - 1) % 3], capturedAt: startedAt - (100 - i) * 1000 });
  }
  /** @type {{ id: number, name: string, bytes: Uint8Array, frames?: number, durationMs?: number, capturedAt?: number | null }[]} */
  const videos = [];
  const makeVideo = (/** @type {number} */ id, /** @type {number} */ count) => {
    const list = Array.from({ length: count }, (_, i) => frames[i % frames.length]);
    const bytes = buildAvi(list, { width: 160, height: 120, microsPerFrame: 125000 });
    return { id, name: `VID_${String(id).padStart(6, '0')}.avi`, bytes, frames: count, durationMs: count * 125, capturedAt: Date.now() };
  };
  /** A listing item (and CAPTURE_COMPLETE / VIDEO_COMPLETE payload). @param {any} x @param {'photo' | 'video'} kind */
  const listed = (x, kind) => {
    const base = kind === 'photo'
      ? { id: x.id, name: x.name, sizeBytes: x.bytes.length }
      : { id: x.id, name: x.name, sizeBytes: x.bytes.length, width: 160, height: 120, frames: x.frames ?? 16, durationMs: x.durationMs ?? 2000, format: 'avi-mjpeg' };
    return v2() ? { ...base, ...itemMeta(x, kind) } : base;
  };
  for (let i = 1; i <= (options.videos ?? 1); i++) videos.push(makeVideo(i, 16));

  const state = {
    deviceState: 'Idle',
    recording: { active: false, frames: 0, elapsedMs: 0, durationMs: 0, startedAt: 0, timer: /** @type {NodeJS.Timeout | null} */ (null) },
    display: { text: '', pages: 0, imageShown: false, framesPresented: 0 },
    mode: 'automatic',
    /** @type {{ method: string, path: string, headers: http.IncomingHttpHeaders, body: Buffer }[]} */
    requests: [],
    /** @type {Buffer | null} */
    lastBitmap: null,
    failures: new Map(),
    wsClients: new Set(),
    /** every text POST /api/display accepted, oldest first */
    displayTexts: /** @type {string[]} */ ([]),
    /** every accepted POST /api/display body (with the 1.4.0 answer-window fields) */
    displayRequests: /** @type {any[]} */ ([]),
    failDisplay: false,
    encoderPosition: 0,
    /** test hook: this many next media downloads answer 500 */
    failMediaCount: 0,
    /** test hook: file names served with their last half cut off */
    truncateMedia: /** @type {Set<string>} */ (new Set()),
    /** test hook: the next downloads (of `name`, or any) are cut ('cut') or hang ('stall') after `afterBytes` bytes */
    interrupts: /** @type {Array<{ afterBytes: number, mode: 'cut' | 'stall', name?: string }>} */ ([]),
    /** test hook: file name -> how many next transfers have one byte flipped (the listing keeps the true CRC) */
    corrupt: /** @type {Map<string, number>} */ (new Map()),
    /** every download: file, status code and first byte */
    transfers: /** @type {Array<{ name: string, status: number, start: number, range: string | null }>} */ ([]),
    /** responses held open by a 'stall' interrupt */
    stalled: /** @type {http.ServerResponse[]} */ ([]),
    /** test hook: no pairing code exists yet (POST /api/pair/show answers 503) */
    noPairingCode: false,
    pairShownAt: 0,
    pairShows: 0,
    /** the firmware's "Already analysing" guard: the requestId of the long press waiting for its answer, or null */
    analysing: /** @type {number | null} */ (null),
    nextRequestId: 1,
  };

  const uptime = () => Date.now() - startedAt;

  /** @param {Record<string, unknown>} event */
  function emit(event) {
    const text = JSON.stringify({ timeMs: uptime(), source: 'device', ...event });
    for (const client of state.wsClients) client.send(text);
  }

  /** @param {string | undefined} header @param {string} ip */
  function checkAuth(header, ip) {
    const f = state.failures.get(ip) ?? { count: 0, until: 0 };
    if (f.until > Date.now()) return { ok: false, status: 429, retry: Math.ceil((f.until - Date.now()) / 1000) };
    const presented = header?.startsWith('Bearer ') ? normalizeCode(header.slice(7)) : '';
    if (presented && presented === token) {
      state.failures.delete(ip);
      return { ok: true };
    }
    if (!presented) return { ok: false, status: 401 };
    f.count += 1;
    if (f.count >= 5) f.until = Date.now() + 30000;
    state.failures.set(ip, f);
    return { ok: false, status: 401 };
  }

  function statusJson() {
    const r = state.recording;
    const status = {
      apiVersion: identity.apiVersion,
      device: {
        state: state.deviceState,
        uptimeMs: uptime(),
        firmware: v2() ? '1.5.0-dev' : '1.2.0-dev',
        fault: '',
        photosSaved: photos.length,
        captureFailures: 0,
        saveFailures: 0,
        requestsRejected: 0,
        lastPhotoId: photos.length ? photos[photos.length - 1].id : null,
        recording: { active: r.active, frames: r.frames, elapsedMs: r.active ? Date.now() - r.startedAt : r.elapsedMs, durationMs: r.durationMs },
      },
      camera: { state: 'Ready', lastError: 'None', captureFailures: 0, sensorPid: 38 },
      storage: {
        state: 'Ready',
        lastResult: 'Ok',
        cardType: 'Sdhc',
        totalBytes: 31914983424,
        freeBytes: 30700000000,
        imageCount: photos.length,
        lastSavedName: photos.length ? photos[photos.length - 1].name : '',
        videoCount: videos.length,
      },
      display: {
        state: 'Ready',
        lastError: 'None',
        panelFound: true,
        address: 60,
        framesPresented: state.display.framesPresented,
        renderFailures: 0,
        textPaged: state.display.pages > 1,
        imageShown: state.display.imageShown,
        width: 128,
        height: 64,
      },
      input: { touch: { state: 'Ready', lastError: 'None', polarityProvisional: true, gestures: 'Ready' }, encoder: { position: 0, pressed: false } },
      network: networkStatus(),
      errors: { warnings: 0, errors: 0, criticals: 0, recent: [] },
    };
    if (v2()) {
      Object.assign(status.device, { bootId: identity.bootId, lastVideoId: videos.length ? videos[videos.length - 1].id : null });
      Object.assign(status.storage, { cardId: identity.cardId, metadataReady: true, metadataErrors: 0 });
      // Field names as in the firmware's PROTOCOL.md (v2); the numbers are
      // synthetic, not measurements.
      Object.assign(status.display, { initFailures: 0, recoveryAttempts: 0, recoveries: 0, retryDelayMs: 0, answer: null });
      Object.assign(status.input.touch, { edgesReplayed: 0, edgeOverflows: 0, droppedEvents: 0, rejectedGlitches: 0 });
      Object.assign(status, {
        time: { valid: true, epochMs: Date.now() },
        analysis: { inFlight: state.analysing !== null, requests: state.nextRequestId - 1, ignoredWhileInFlight: 0 },
        diagnostics: {
          internalHeapFreeBytes: 182_000,
          internalHeapMinFreeBytes: 151_000,
          internalLargestFreeBlockBytes: 110_000,
          psramFreeBytes: 4_100_000,
          stackFreeBytes: { loop: 5200, http: 3100, ble: null },
          loopMaxMs: 41,
          loopStalls: 0,
          loopStallThresholdMs: 200,
          loopWatchdog: false,
        },
      });
    }
    return status;
  }

  function networkStatus() {
    return {
      wifi: { state: 'StationConnected', connected: true, ssid: 'MockNet', ipv4: '127.0.0.1', rssiDbm: -55, channel: 6, connectedForMs: uptime(), reconnectCount: 0, lastError: 'None' },
      selection: { mode: state.mode, manualSlot: null, policyState: 'Connected', savedCount: 1, currentSlot: 0, scanCount: 1, waitRemainingMs: 0 },
      gateway: { known: true, latencyMs: 9, lossPercent: 0, ageMs: 4000 },
      internet: { state: 'Unknown', ageMs: null },
      mdns: { active: true, hostname: identity.hostname },
      setup: { phase: 'Off', ssid: '' },
      clients: { webSocket: state.wsClients.size, lastRequestAgeMs: 0 },
    };
  }

  function finishRecording() {
    const r = state.recording;
    if (!r.active) return;
    if (r.timer) clearTimeout(r.timer);
    const elapsed = Date.now() - r.startedAt;
    const count = Math.max(1, Math.min(240, Math.round(elapsed / 125)));
    const video = makeVideo((videos.at(-1)?.id ?? 0) + 1, count);
    videos.push(video);
    r.active = false;
    r.elapsedMs = elapsed;
    r.frames = count;
    state.deviceState = 'Idle';
    emit({ event: 'VIDEO_COMPLETE', video: listed(video, 'video') });
  }

  /**
   * @param {http.ServerResponse} res @param {number} status @param {unknown} body
   * @param {Record<string, string>} [headers]
   */
  function json(res, status, body, headers = {}) {
    res.writeHead(status, { 'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'no-store', ...headers });
    res.end(JSON.stringify(body));
  }
  const fail = (/** @type {http.ServerResponse} */ res, /** @type {number} */ status, /** @type {string} */ code, /** @type {string} */ message, headers = {}) =>
    json(res, status, { error: { code, message } }, headers);

  /** @param {http.ServerResponse} res @param {http.IncomingMessage} req @param {{ id: number, name: string, bytes: Uint8Array }} item @param {string} type */
  function sendMedia(res, req, item, type) {
    const etag = `"${item.id}-${item.bytes.length}"`;
    if (req.headers['if-none-match'] === etag) {
      res.writeHead(304, { ETag: etag });
      res.end();
      return;
    }
    if (state.failMediaCount > 0) {
      state.failMediaCount -= 1;
      fail(res, 500, 'StorageError', 'The file could not be read');
      return;
    }
    let bytes = state.truncateMedia.has(item.name) ? item.bytes.subarray(0, Math.floor(item.bytes.length / 2)) : item.bytes;
    const corrupt = state.corrupt.get(item.name) ?? 0;
    if (corrupt > 0) {
      bytes = Uint8Array.from(bytes);
      bytes[Math.floor(bytes.length / 2)] ^= 0xff;
      if (corrupt === 1) state.corrupt.delete(item.name);
      else state.corrupt.set(item.name, corrupt - 1);
    }
    const total = bytes.length;
    /** @type {Record<string, string>} */
    const headers = { 'Content-Type': type, 'Content-Disposition': `inline; filename="${item.name}"`, 'Cache-Control': 'no-cache', ETag: etag };
    let status = 200;
    let start = 0;
    let end = total - 1;
    const range = typeof req.headers.range === 'string' ? req.headers.range : null;
    if (v2()) {
      headers['Accept-Ranges'] = 'bytes';
      // One range only; a malformed or multi-range header is ignored (200).
      const m = range ? /^bytes=(\d+)-(\d*)$/.exec(range.trim()) : null;
      if (m) {
        const first = Number(m[1]);
        const last = m[2] === '' ? total - 1 : Number(m[2]);
        if (first >= total || first > last) {
          state.transfers.push({ name: item.name, status: 416, start: first, range });
          res.writeHead(416, { 'Content-Range': `bytes */${total}`, 'Content-Type': 'application/json' });
          res.end(JSON.stringify({ error: { code: 'RangeNotSatisfiable', message: 'The range is outside the file' } }));
          return;
        }
        status = 206;
        start = first;
        end = Math.min(last, total - 1);
        headers['Content-Range'] = `bytes ${start}-${end}/${total}`;
      }
    }
    state.transfers.push({ name: item.name, status, start, range });
    const at = state.interrupts.findIndex((x) => !x.name || x.name === item.name);
    const interrupt = at >= 0 ? state.interrupts.splice(at, 1)[0] : null;
    // No Content-Length (chunked), as the firmware may send: clients must not rely on it.
    res.writeHead(status, headers);
    const body = bytes.subarray(start, end + 1);
    const limit = interrupt ? Math.min(interrupt.afterBytes, body.length) : body.length;
    let sent = 0;
    const pump = () => {
      while (sent < limit) {
        const piece = Buffer.from(body.subarray(sent, Math.min(sent + chunkBytes, limit)));
        sent += piece.length;
        const last = sent >= limit;
        const flushed = res.write(piece, last && interrupt && limit < body.length ? () => afterCut() : undefined);
        if (!flushed && !last) {
          res.once('drain', pump);
          return;
        }
      }
      if (!interrupt || limit >= body.length) res.end();
      else if (limit === 0) afterCut();
    };
    const afterCut = () => {
      if (interrupt?.mode === 'stall') state.stalled.push(res);
      else setTimeout(() => res.socket?.destroy(), 20);
    };
    pump();
  }

  /**
   * v1: newest first, `before` paging. v2 adds `after=<id>`: oldest first.
   * @template {{ id: number }} T @param {T[]} list @param {URLSearchParams} q @param {number} def @param {number} max
   */
  function page(list, q, def, max) {
    const limit = q.has('limit') ? Number(q.get('limit')) : def;
    if (!Number.isInteger(limit) || limit < 1 || limit > max) return null;
    if (v2() && q.has('after')) {
      if (q.has('before')) return 'conflict';
      const after = Number(q.get('after'));
      if (!Number.isInteger(after) || after < 0) return null;
      const oldest = [...list].sort((a, b) => a.id - b.id).filter((x) => x.id > after);
      return { items: oldest.slice(0, limit), more: oldest.length > limit, before: null, after, limit, total: list.length };
    }
    const before = q.has('before') ? Number(q.get('before')) : Infinity;
    const newest = [...list].sort((a, b) => b.id - a.id).filter((x) => x.id < before);
    return { items: newest.slice(0, limit), more: newest.length > limit, before: q.has('before') ? before : null, limit, total: list.length };
  }

  const server = http.createServer((req, res) => {
    /** @type {Buffer[]} */
    const chunks = [];
    req.on('data', (c) => chunks.push(c));
    req.on('end', () => {
      const body = Buffer.concat(chunks);
      const url = new URL(req.url ?? '/', 'http://device');
      const p = url.pathname;
      // Test control (browser end-to-end tests only; MOCK_CONTROL=1): makes
      // the mock behave as if the wearer pressed something.
      if (options.control && p === '/__mock/emit' && req.method === 'POST') {
        emit(JSON.parse(body.toString() || '{}'));
        return json(res, 200, { ok: true });
      }
      if (options.control && p === '/__mock/state' && req.method === 'GET') {
        return json(res, 200, { displayTexts: state.displayTexts, lastDisplay: state.displayRequests.at(-1) ?? null, displayRequests: state.displayRequests.length, webSockets: state.wsClients.size, pairShows: state.pairShows });
      }
      // Failure scenarios for the browser checks: an OLED that refuses text,
      // other glasses at this address, a photo the card holds damaged.
      if (options.control && p === '/__mock/control' && req.method === 'POST') {
        const c = JSON.parse(body.toString() || '{}');
        if (typeof c.failDisplay === 'boolean') state.failDisplay = c.failDisplay;
        if (typeof c.deviceId === 'string') identity.deviceId = c.deviceId;
        /** @type {Record<string, unknown>} */
        const out = { deviceId: identity.deviceId, failDisplay: state.failDisplay };
        if (c.damagedPhoto) {
          const id = (photos.at(-1)?.id ?? 0) + 1;
          const photo = { id, name: `IMG_${String(id).padStart(6, '0')}.jpg`, bytes: photoFiles[0].subarray(0, photoFiles[0].length >> 1), capturedAt: Date.now() };
          photos.push(photo); // cut on the card: the CRC matches, the JPEG has no end marker
          emit({ event: 'CAPTURE_COMPLETE', source: 'button', photo: listed(photo, 'photo') });
          out.damagedPhoto = photo.name;
        }
        if (c.dropClients) for (const client of wss.clients) client.terminate();
        return json(res, 200, out);
      }
      state.requests.push({ method: req.method ?? '', path: p + url.search, headers: req.headers, body });
      if (req.method === 'GET' && p === '/api/info') {
        if (!v2()) return json(res, 200, { name: 'VisionX V1', apiVersion: 1, firmware: '1.2.0-dev', authRequired: true, pairingCodeExists: true });
        return json(res, 200, {
          name: 'VisionX V1',
          apiVersion: 2,
          firmware: '1.5.0-dev',
          authRequired: true,
          pairingCodeExists: !state.noPairingCode,
          deviceId: identity.deviceId,
          cardId: identity.cardId,
          bootId: identity.bootId,
          displayWindowPages: identity.displayWindowPages,
          time: { valid: true, epochMs: Date.now() },
          features: MOCK_FEATURES,
        });
      }
      // Public (no auth): shows the code on the OLED; never sends it.
      if (v2() && req.method === 'POST' && p === '/api/pair/show') {
        if (state.noPairingCode) return fail(res, 503, 'NotPaired', 'No pairing code exists yet');
        if (state.deviceState === 'Recording') return fail(res, 409, 'Busy', 'Device is busy (Recording)');
        const wait = state.pairShownAt + 15000 - Date.now();
        if (wait > 0) return fail(res, 429, 'TooManyRequests', 'The code was shown moments ago', { 'Retry-After': String(Math.ceil(wait / 1000)) });
        state.pairShownAt = Date.now();
        state.pairShows += 1;
        return json(res, 202, { shownForMs: 60000 });
      }
      const auth = checkAuth(req.headers.authorization, req.socket.remoteAddress ?? '');
      if (!auth.ok) {
        if (auth.status === 429) fail(res, 429, 'TooManyAttempts', 'Too many wrong pairing codes', { 'Retry-After': String(auth.retry) });
        else fail(res, 401, 'Unauthorized', 'Pair this dashboard: enter the pairing code shown on the glasses', { 'WWW-Authenticate': 'Bearer' });
        return;
      }
      const route = `${req.method} ${p}`;
      /** @type {RegExpExecArray | null} */
      let m;
      if (route === 'GET /api/status') return json(res, 200, statusJson());
      if (route === 'GET /api/network') {
        return json(res, 200, {
          mode: state.mode,
          manualSlot: null,
          ...networkStatus(),
          saved: [{ slot: 0, ssid: 'MockNet', phoneHotspot: false, open: false, successes: 3, current: true, gateway: { latencyMs: 9, lossPercent: 0 }, score: 72 }],
          scan: { id: 1, networks: [{ ssid: 'MockNet', rssiDbm: -55, channel: 6, secured: true, saved: true }] },
        });
      }
      if (route === 'GET /api/photos') {
        const pg = page(photos, url.searchParams, 12, 50);
        if (pg === 'conflict') return fail(res, 400, 'InvalidArgument', 'after and before cannot be combined');
        if (!pg) return fail(res, 400, 'InvalidArgument', 'limit must be 1-50');
        return json(res, 200, {
          total: pg.total, offset: 0, before: pg.before, limit: pg.limit, more: pg.more,
          photos: pg.items.map((x) => listed(x, 'photo')),
        });
      }
      if (req.method === 'GET' && (m = /^\/api\/photos\/(\d+)$/.exec(p))) {
        const item = photos.find((x) => x.id === Number(m?.[1]));
        return item ? sendMedia(res, req, item, 'image/jpeg') : fail(res, 404, 'NotFound', 'No such photo');
      }
      if (route === 'GET /api/videos') {
        const pg = page(videos, url.searchParams, 10, 20);
        if (pg === 'conflict') return fail(res, 400, 'InvalidArgument', 'after and before cannot be combined');
        if (!pg) return fail(res, 400, 'InvalidArgument', 'limit must be 1-20');
        return json(res, 200, {
          total: pg.total, before: pg.before, limit: pg.limit, more: pg.more,
          videos: pg.items.map((v) => listed(v, 'video')),
        });
      }
      if (req.method === 'GET' && (m = /^\/api\/videos\/(\d+)$/.exec(p))) {
        const item = videos.find((x) => x.id === Number(m?.[1]));
        return item ? sendMedia(res, req, item, 'video/x-msvideo') : fail(res, 404, 'NotFound', 'No such video');
      }
      if (route === 'POST /api/capture') {
        if (state.deviceState !== 'Idle') return fail(res, 409, 'Busy', `Device is busy (${state.deviceState})`);
        const id = (photos.at(-1)?.id ?? 0) + 1;
        const photo = { id, name: `IMG_${String(id).padStart(6, '0')}.jpg`, bytes: photoFiles[(id - 1) % 3], capturedAt: Date.now() };
        photos.push(photo);
        emit({ event: 'CAPTURE_COMPLETE', source: 'dashboard', photo: listed(photo, 'photo') });
        return json(res, 200, { photo: listed(photo, 'photo') });
      }
      if (route === 'POST /api/video/start') {
        if (state.deviceState !== 'Idle') return fail(res, 409, 'Busy', `Device is busy (${state.deviceState})`);
        let duration = 10000;
        if (body.length) {
          try {
            duration = JSON.parse(body.toString()).durationMs ?? 10000;
          } catch {
            return fail(res, 400, 'InvalidArgument', 'Body must be JSON');
          }
        }
        if (!Number.isInteger(duration) || duration < 1000 || duration > 30000) return fail(res, 400, 'InvalidArgument', 'durationMs must be 1000-30000');
        const r = state.recording;
        Object.assign(r, { active: true, frames: 0, elapsedMs: 0, durationMs: duration, startedAt: Date.now() });
        r.timer = setTimeout(finishRecording, duration);
        state.deviceState = 'Recording';
        emit({ event: 'VIDEO_STARTED', source: 'dashboard', durationMs: duration });
        return json(res, 200, { recording: true, durationMs: duration });
      }
      if (route === 'POST /api/video/stop') {
        if (!state.recording.active) return fail(res, 409, 'NotAllowed', 'Not recording');
        setTimeout(finishRecording, 50);
        return json(res, 200, { ok: true });
      }
      if (route === 'POST /api/display') {
        if (state.failDisplay) return fail(res, 409, 'ErrorScreenActive', 'The OLED shows an error screen; text is shown after recovery');
        let parsed;
        try {
          parsed = JSON.parse(body.toString());
        } catch {
          return fail(res, 400, 'InvalidArgument', 'Body must be JSON');
        }
        if (typeof parsed.text !== 'string') return fail(res, 400, 'InvalidArgument', 'text is required');
        if (Buffer.byteLength(parsed.text) > 480) return fail(res, 413, 'TextTooLong', 'Text over 480 bytes');
        const d = parsed.durationMs ?? 0;
        if (!Number.isInteger(d) || d < 0 || d > 600000) return fail(res, 400, 'InvalidArgument', 'durationMs must be 0-600000');
        // Firmware 1.4.0 answer windows (ApiJson.cpp readTextPaging).
        if (parsed.answerId !== undefined) {
          const { answerId, totalPages } = parsed;
          const firstPage = parsed.firstPage ?? 0;
          const pg = parsed.page ?? firstPage;
          if (!Number.isInteger(answerId) || answerId < 1) return fail(res, 400, 'InvalidArgument', 'answerId must be 1-2147483647');
          if (!Number.isInteger(totalPages)) return fail(res, 400, 'InvalidArgument', 'totalPages is required with answerId');
          if (!Number.isInteger(firstPage) || !Number.isInteger(pg) || !(firstPage >= 0 && firstPage <= pg && pg < totalPages && totalPages <= 2000)) {
            return fail(res, 400, 'InvalidArgument', 'firstPage <= page < totalPages <= 2000 is required');
          }
          if (parsed.text.split('\n').some((/** @type {string} */ l) => l.length > 21)) return fail(res, 400, 'InvalidArgument', 'mock: answer lines must be pre-wrapped to 21 columns');
        }
        const cleared = parsed.text === '';
        // Firmware 1.5: a display carrying the pending requestId clears the analysis guard.
        if (state.analysing !== null && parsed.requestId === state.analysing) state.analysing = null;
        state.displayRequests.push(parsed);
        // As the firmware counts: paged pages only (3 lines + indicator), so 0
        // for text that fits one screen (4 lines) and for a clear.
        const lines = parsed.answerId !== undefined ? parsed.text.split('\n').length : wrapWords(foldText(parsed.text).text).length;
        const pages = cleared ? 0 : parsed.answerId !== undefined ? Math.ceil(lines / 3) : lines <= 4 ? 0 : Math.min(8, Math.ceil(lines / 3));
        state.display = { text: parsed.text, pages, imageShown: false, framesPresented: state.display.framesPresented + 1 };
        state.displayTexts.push(parsed.text);
        emit({ event: 'DISPLAY_UPDATE', source: 'dashboard', text: parsed.text.slice(0, 47), pages, cleared });
        return json(res, 200, { ok: true, cleared, pages, truncatedOnDisplay: false });
      }
      if (route === 'POST /api/display/bitmap') {
        const pages = Number(url.searchParams.get('pages'));
        if (!Number.isInteger(pages) || pages < 1 || pages > 8) return fail(res, 400, 'InvalidArgument', 'pages must be 1-8');
        if (body.length !== pages * 1024) return fail(res, 400, 'InvalidArgument', `Body must be ${pages * 1024} bytes`);
        state.lastBitmap = body;
        state.display = { text: '', pages, imageShown: true, framesPresented: state.display.framesPresented + 1 };
        return json(res, 200, { ok: true, pages });
      }
      if (route === 'POST /api/network/mode') {
        try {
          const parsed = JSON.parse(body.toString());
          if (!['automatic', 'phonePriority', 'manual'].includes(parsed.mode)) throw new Error();
          state.mode = parsed.mode;
          return json(res, 200, { ok: true, mode: state.mode });
        } catch {
          return fail(res, 400, 'InvalidArgument', 'Unknown mode');
        }
      }
      if (route === 'POST /api/network/scan' || route === 'POST /api/network/internet-check' || route === 'POST /api/network/setup') {
        return json(res, 200, { ok: true });
      }
      fail(res, 404, 'NotFound', 'No such endpoint');
    });
  });

  const wss = new WebSocketServer({ server, path: '/ws' });
  wss.on('connection', (ws, req) => {
    let authed = false;
    const deadline = setTimeout(() => {
      if (!authed) ws.close();
    }, 5000);
    ws.on('message', (data) => {
      const text = data.toString();
      if (!authed) {
        let presented = '';
        try {
          const msg = JSON.parse(text);
          if (msg.type === 'auth' && typeof msg.token === 'string') presented = msg.token;
        } catch {
          /* not JSON */
        }
        const check = checkAuth(presented ? `Bearer ${presented}` : undefined, req.socket.remoteAddress ?? '');
        if (!check.ok) {
          ws.send('{"event":"AUTH_FAILED"}');
          ws.close();
          return;
        }
        authed = true;
        clearTimeout(deadline);
        state.wsClients.add(ws);
        ws.send(
          JSON.stringify(
            v2()
              ? { event: 'DEVICE_CONNECTED', timeMs: uptime(), source: 'device', apiVersion: 2, firmware: '1.5.0-dev', deviceId: identity.deviceId, cardId: identity.cardId, bootId: identity.bootId }
              : { event: 'DEVICE_CONNECTED', timeMs: uptime(), source: 'device', apiVersion: 1, firmware: '1.2.0-dev' },
          ),
        );
        return;
      }
      if (text === 'ping') ws.send('{"event":"PONG"}');
    });
    ws.on('close', () => {
      clearTimeout(deadline);
      state.wsClients.delete(ws);
    });
  });

  return {
    server,
    state,
    get token() {
      return token;
    },
    emit,
    /** The card's files (tests may change them, e.g. to model a reformatted card). */
    photos,
    videos,
    /** deviceId, cardId, bootId, apiVersion, hostname: tests may change them. */
    identity,
    /**
     * An encoder long press: ANALYZE_MEDIA with a new requestId, as the
     * firmware sends it (the guard stays until a display carries the id).
     * @param {{ photoId?: number, videoId?: number, requestId?: number }} [o]
     */
    longPress(o = {}) {
      const requestId = o.requestId ?? state.nextRequestId++;
      if (state.analysing === null) state.analysing = requestId;
      emit({ event: 'ANALYZE_MEDIA', source: 'encoder', requestId, photoId: o.photoId ?? photos.at(-1)?.id ?? 0, videoId: o.videoId ?? videos.at(-1)?.id ?? 0, ...(v2() ? { bootId: identity.bootId } : {}) });
      return requestId;
    },
    /** The wearer double-taps the touch pad: a photo, as POST /api/capture but from touch. */
    doubleTap() {
      if (state.deviceState !== 'Idle') return null;
      const id = (photos.at(-1)?.id ?? 0) + 1;
      const photo = { id, name: `IMG_${String(id).padStart(6, '0')}.jpg`, bytes: photoFiles[(id - 1) % 3], capturedAt: Date.now() };
      photos.push(photo);
      emit({ event: 'CAPTURE_COMPLETE', source: 'touch', photo: listed(photo, 'photo') });
      return photo.name;
    },
    /** The wearer holds the touch pad 1 s: starts a 30 s recording, or stops the running one. */
    hold() {
      const r = state.recording;
      if (r.active) {
        emit({ event: 'VIDEO_STOPPING', source: 'touch', elapsedMs: Date.now() - r.startedAt });
        setTimeout(finishRecording, 50);
        return 'stopping';
      }
      Object.assign(r, { active: true, frames: 0, elapsedMs: 0, durationMs: 30000, startedAt: Date.now() });
      r.timer = setTimeout(finishRecording, 30000);
      state.deviceState = 'Recording';
      emit({ event: 'VIDEO_STARTED', source: 'touch', durationMs: 30000 });
      return 'started';
    },
    /** The wearer turns the encoder with no answer on the OLED. @param {number} [delta] */
    rotate(delta = 1) {
      state.encoderPosition += delta;
      emit({ event: 'ENCODER_ROTATION', source: 'encoder', delta, position: state.encoderPosition });
    },
    /** The wearer turns the encoder on a paged answer. @param {number} answerId @param {number} page @param {1 | -1} [direction] */
    pageRequest(answerId, page, direction = 1) {
      emit({ event: 'DISPLAY_PAGE_REQUEST', source: 'encoder', answerId, page, direction });
    },
    /** Firmware 1.2-1.4 (1) or 1.5 (2). @param {1 | 2} version */
    setApiVersion(version) {
      identity.apiVersion = version;
    },
    /** @param {string} name */
    setHostname(name) {
      identity.hostname = name;
    },
    /** A reboot: a new bootId, requestIds from 1 again, no analysis guard, every socket closed. */
    reboot() {
      identity.bootId = randomBytes(4).toString('hex');
      state.nextRequestId = 1;
      state.analysing = null;
      for (const client of wss.clients) client.terminate();
    },
    /**
     * A new address: stops listening and listens on another port (as a new
     * DHCP lease would). Open connections are cut. @param {number} [port] @returns {Promise<number>}
     */
    async moveTo(port = 0) {
      for (const client of wss.clients) client.terminate();
      for (const r of state.stalled.splice(0)) r.socket?.destroy();
      await new Promise((resolve) => {
        server.close(() => resolve(undefined));
        server.closeAllConnections();
      });
      return new Promise((resolve) => {
        server.listen(port, '127.0.0.1', () => resolve(/** @type {import('node:net').AddressInfo} */ (server.address()).port));
      });
    },
    /** Like `auth new` on the console: a new code, every event socket closed. @param {string} next */
    rotateToken(next) {
      token = normalizeCode(next);
      for (const client of wss.clients) client.terminate();
    },
    /** A network glitch: every event socket drops. */
    dropClients() {
      for (const client of wss.clients) client.terminate();
    },
    /** Open WebSocket connections (authenticated or not). */
    get socketCount() {
      return wss.clients.size;
    },
    /** @param {number} [port] @param {string} [host] */
    listen(port = 0, host = '127.0.0.1') {
      return new Promise((resolve) => {
        server.listen(port, host, () => {
          const address = /** @type {import('node:net').AddressInfo} */ (server.address());
          resolve(address.port);
        });
      });
    },
    close() {
      if (state.recording.timer) clearTimeout(state.recording.timer);
      for (const r of state.stalled.splice(0)) r.socket?.destroy();
      for (const client of wss.clients) client.terminate();
      wss.close();
      return new Promise((resolve) => server.close(() => resolve(undefined)));
    },
  };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const device = createMockDevice({ control: process.env.MOCK_CONTROL === '1' });
  const port = Number(process.env.MOCK_PORT) || 8090;
  device.listen(port).then(() => {
    const code = device.token.match(/.{4}/g)?.join('-');
    console.log('MOCK DEVICE (not the glasses; synthetic test-pattern media)');
    console.log(`  address:      127.0.0.1:${port}`);
    console.log(`  pairing code: ${code}`);
    console.log('  Start the website with VISIONX_ALLOW_LOOPBACK_DEVICE=1 to connect to it.');
  });
}
