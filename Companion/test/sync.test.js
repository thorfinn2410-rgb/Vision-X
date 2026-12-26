// @ts-check
// Protocol v2 sync, pairing and access, against the MOCK device (synthetic
// media, not the glasses): the photo journey, Range resume, CRC rejection,
// v2 keys and migration, v1 reduced mode, the persistent queue, recording
// pause, the status cache, wrong-device protection, the Keychain pairing
// store (a fake `security`), pair/request and the LAN access guards.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import zlib from 'node:zlib';
import { readFileSync } from 'node:fs';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { buildAvi } from '../mock/avi.js';
import { createMockDevice, itemMeta } from '../mock/mockDevice.js';
import { lanAddresses } from '../server/access.js';
import { keychainStore } from '../server/ai/credentials.js';
import { DeviceGateway } from '../server/device/gateway.js';
import { CSRF, eventually, startStack } from './helpers.js';

const photo1 = readFileSync(new URL('../mock/fixtures/photo-1.jpg', import.meta.url));
const photo2 = readFileSync(new URL('../mock/fixtures/photo-2.jpg', import.meta.url));
const frameJpegs = Array.from({ length: 8 }, (_, i) => new Uint8Array(readFileSync(new URL(`../mock/fixtures/frame-${i}.jpg`, import.meta.url))));
const GLASSES = 'vx-0a1b2c3d4e5f';
const CARD = '0123456789abcdef';
const key = (/** @type {string} */ kind, /** @type {number} */ id, card = CARD) => `${GLASSES}~${card}~${kind}~${id}`;
const crcOf = (/** @type {Uint8Array} */ b, offset = 0) => zlib.crc32(b.subarray(offset)).toString(16).padStart(8, '0');
const sleep = (/** @type {number} */ ms) => new Promise((r) => setTimeout(r, ms));

/** @type {Array<Awaited<ReturnType<typeof startStack>>>} */
let stacks = [];
afterEach(async () => {
  for (const s of stacks.reverse()) await s.close().catch(() => {});
  stacks = [];
});

/** @param {Parameters<typeof startStack>[0]} [options] */
async function stack(options) {
  const s = await startStack({ library: { backoffMs: [50, 50, 50, 50, 50] }, ...options });
  stacks.push(s);
  return s;
}

/** Connected, paired and remembered (background on), live. @param {Parameters<typeof startStack>[0]} [options] */
async function live(options) {
  const s = await stack(options);
  await s.connect();
  const res = await s.post('/gateway/background', { enabled: true }, s.auth);
  expect(res.status).toBe(200);
  await eventually(() => s.session.state === 'live');
  return s;
}

/** @param {Awaited<ReturnType<typeof startStack>>} s */
const mediaGets = (s) => s.device.state.requests.filter((r) => r.method === 'GET' && /^\/api\/(photos|videos)\/\d+/.test(r.path)).length;
/** @param {Awaited<ReturnType<typeof startStack>>} s @param {string} name */
const transfersOf = (s, name) => s.device.state.transfers.filter((t) => t.name === name);
/** @param {Awaited<ReturnType<typeof startStack>>} s */
const overview = async (s, headers = {}) => (await s.fetch('/gateway/overview', { headers })).json();
/** @param {string} dir */
const filesIn = (dir) => (fs.existsSync(dir) ? fs.readdirSync(dir, { recursive: true }).map(String) : []);

/**
 * The journey, step by step: capture → sync → ANALYZE_MEDIA → job → (fake)
 * Gemini → OLED windows → paging.
 * @param {Awaited<ReturnType<typeof startStack>>} s
 */
const journey = {
  /** POST /api/capture through the gateway (as the website does). */
  async capture(s) {
    const res = await s.fetch('/device/api/capture', { method: 'POST', headers: { ...CSRF, ...s.auth } });
    expect(res.status).toBe(200);
    return /** @type {{ photo: any }} */ (await res.json()).photo;
  },
  /** Waits until the gateway's library holds the verified original. @param {Awaited<ReturnType<typeof startStack>>} s @param {string} k */
  async synced(s, k) {
    await eventually(() => s.library.get(k)?.status === 'synced', 8000);
    return /** @type {import('../server/library/library.js').Item} */ (s.library.get(k));
  },
  /**
   * An encoder long press (ANALYZE_MEDIA with a requestId); waits for the job to finish.
   * @param {Awaited<ReturnType<typeof startStack>>} s @param {{ photoId?: number, videoId?: number }} [o]
   */
  async analyze(s, o) {
    const requestId = s.device.longPress(o);
    await eventually(() => s.jobs.list().jobs[0]?.requestId === requestId && ['done', 'failed', 'deliveryFailed', 'cancelled'].includes(s.jobs.list().jobs[0].state), 8000);
    return { requestId, job: /** @type {import('../server/ai/jobs.js').Job} */ (s.jobs.get(s.jobs.list().jobs[0].id)) };
  },
  /** The OLED windows the glasses accepted for an answer. @param {Awaited<ReturnType<typeof startStack>>} s @param {number} answerId */
  oled(s, answerId) {
    return s.device.state.displayRequests.filter((d) => d.answerId === answerId);
  },
};

describe('photo journey (critical path, mock v2 device)', () => {
  it('capture → CAPTURE_COMPLETE → automatic sync → verified original under the v2 key; a cut transfer resumes after a reconnect, without duplicates', async () => {
    // A long back-off: the resume can only come from the reconnect.
    const s = await live({ mock: { photos: 0, videos: 0 }, library: { backoffMs: [60_000] } });

    // 1. Capture, event, automatic sync, verification.
    const first = await journey.capture(s);
    expect(first).toMatchObject({ id: 1, name: 'IMG_000001.jpg', crcOffset: 0, timeValid: true });
    const item1 = await journey.synced(s, key('photo', 1));
    const file1 = /** @type {string} */ (s.library.filePath(item1.key));
    const card1 = s.device.photos[0].bytes;
    expect(readFileSync(file1).equals(Buffer.from(card1))).toBe(true);
    expect(item1).toMatchObject({ glassesId: GLASSES, cardId: CARD, crc32: first.crc32, capturedAt: first.capturedAt, attempts: 0 });
    expect(crcOf(readFileSync(file1))).toBe(first.crc32);

    // 2. The next photo's download is cut after 1500 bytes.
    s.device.state.interrupts.push({ afterBytes: 1500, mode: 'cut' });
    const second = await journey.capture(s);
    const k2 = key('photo', second.id);
    await eventually(() => s.library.get(k2)?.attempts === 1 && s.library.get(k2)?.status === 'pending', 8000);
    expect(s.library.get(k2)?.partBytes).toBe(1500);
    expect(s.library.status().queueItems[0]).toMatchObject({ key: k2, state: 'pending', attempts: 1, partBytes: 1500 });

    // 3. The connection to the glasses drops and comes back: the download resumes.
    s.device.dropClients();
    await eventually(() => s.session.reconnects >= 1 && s.session.state === 'live', 8000);
    const item2 = await journey.synced(s, k2);
    const t = transfersOf(s, second.name);
    expect(t.map((x) => [x.status, x.start])).toEqual([
      [200, 0],
      [206, 1500],
    ]);
    expect(t[1].range).toBe('bytes=1500-');
    expect(readFileSync(/** @type {string} */ (s.library.filePath(k2))).equals(Buffer.from(s.device.photos[1].bytes))).toBe(true);
    expect(item2.crc32).toBe(second.crc32);

    // 4. No duplicates: two items, two files, no .part left.
    await s.post('/library/sync');
    expect(s.library.list().items.map((i) => i.key).sort()).toEqual([key('photo', 1), key('photo', 2)]);
    const files = filesIn(path.join(s.stateDir, 'Media', 'photos'));
    expect(files.filter((f) => f.endsWith('.jpg'))).toHaveLength(2);
    expect(files.some((f) => f.endsWith('.part'))).toBe(false);
    const st = s.library.status();
    expect(st).toMatchObject({ mode: 'v2', paused: null, queue: { total: 0 }, transfer: null });
    expect(st.lastSuccessAt).toBeGreaterThan(0);
  });
});

describe('AI journey (critical path, mock v2 device + fake Gemini)', () => {
  it('capture → sync → ANALYZE_MEDIA → job → Gemini → summary-first OLED windows with the requestId → paging to the last page', async () => {
    const s = await live({ mock: { photos: 0, videos: 0, displayWindowPages: 4 } });
    const answer = Array.from({ length: 60 }, (_, i) => `Sentence number ${i + 1} describes the scene.`).join(' ');
    s.gemini.answer = `SUMMARY: A long description of a street scene.\n\n${answer}`;

    // 1-2. Capture and automatic sync.
    const photo = await journey.capture(s);
    await journey.synced(s, key('photo', photo.id));
    // 3-5. Long press → job → Gemini (fake), with the photo the glasses named.
    const { requestId, job } = await journey.analyze(s, { photoId: photo.id });
    expect(job).toMatchObject({
      state: 'done',
      trigger: 'glasses',
      requestId,
      summary: 'A long description of a street scene.',
      summarySource: 'model',
      answer,
      media: [expect.objectContaining({ key: key('photo', photo.id) })],
      delivery: { state: 'delivered', windowPages: 4, summaryPages: 1 },
    });
    expect(s.gemini.generations[0].images).toEqual([{ mimeType: 'image/jpeg', bytes: photo.sizeBytes }]);

    // 6. The first window: the summary first, then the full answer; 4 pages (displayWindowPages); the requestId clears the guard.
    const answerId = /** @type {number} */ (job.delivery.answerId);
    const total = /** @type {number} */ (job.delivery.totalPages);
    expect(total).toBeGreaterThan(12);
    const [first] = journey.oled(s, answerId);
    expect(first).toMatchObject({ requestId, firstPage: 0, page: 0, totalPages: total, manual: true });
    const lines = first.text.split('\n');
    expect(lines.slice(0, 4)).toEqual(['Summary', 'A long description of', 'a street scene.', 'Full answer']);
    expect(lines).toHaveLength(4 * 3);
    expect(s.device.state.analysing).toBeNull();

    // 7. DISPLAY_PAGE_REQUEST paging forward to the last page, every window with the requestId.
    const all = [...lines];
    for (let page = 4; page < total; page += 4) {
      s.device.pageRequest(answerId, page, 1);
      await eventually(() => journey.oled(s, answerId).some((d) => d.firstPage === page));
      const w = journey.oled(s, answerId).find((d) => d.firstPage === page);
      expect(w).toMatchObject({ requestId, page, totalPages: total });
      all.push(...w.text.split('\n'));
    }
    expect(all.slice(4).join(' ')).toBe(answer); // the whole answer reached the glasses, in order
    // And back from the last page.
    s.device.pageRequest(answerId, total - 1, -1);
    await eventually(() => journey.oled(s, answerId).some((d) => d.page === total - 1 && d.firstPage === total - 4));
  });

  it('video: record → sync → Video Scene Summary → at most 8 valid frames in time order, sent as labelled stills', async () => {
    const s = await live({ mock: { photos: 0, videos: 0 } });
    expect((await s.post('/ai/prompts/active', { id: 'video-summary' })).status).toBe(200);
    const rec = await s.fetch('/device/api/video/start', { method: 'POST', headers: { ...CSRF, ...s.auth, 'Content-Type': 'application/json' }, body: JSON.stringify({ durationMs: 1500 }) });
    expect(rec.status).toBe(200);
    await journey.synced(s, key('video', 1));
    const { job } = await journey.analyze(s, { videoId: 1 });
    expect(job).toMatchObject({ state: 'done', selectionSource: 'profile', mediaRule: { photos: 0, video: true, frames: 8 } });
    const video = job.media[0];
    expect(job.media).toHaveLength(1);
    expect(video.totalFrames).toBeGreaterThan(8);
    const times = (video.frames ?? []).map((f) => f.timeMs);
    expect(times).toHaveLength(8);
    for (let i = 1; i < times.length; i++) expect(times[i]).toBeGreaterThan(times[i - 1]);
    const g = s.gemini.generations[0];
    expect(g.images).toHaveLength(8);
    expect(g.texts[0]).toMatch(/no audio\): 8 still frames sampled in time order\. Frame 1 of 8/);
    expect(g.texts.at(-1)).toBe(job.promptText);
  });
});

describe('sync v2', () => {
  it('rejects a copy whose CRC-32 differs, retries it, and never overwrites a verified original', async () => {
    const s = await live({ mock: { photos: 2, videos: 0 } });
    await eventually(() => s.library.status().photos === 2, 8000);
    const originalFile = /** @type {string} */ (s.library.filePath(key('photo', 2)));
    const original = readFileSync(originalFile);
    // Another card with another IMG_000002.jpg; its first transfer is corrupted.
    s.device.identity.cardId = 'fedcba9876543210';
    s.device.photos.splice(0, 2, { id: 2, name: 'IMG_000002.jpg', bytes: new Uint8Array(photo1) });
    s.device.state.corrupt.set('IMG_000002.jpg', 1);
    await s.post('/library/sync');
    const fresh = await journey.synced(s, key('photo', 2, 'fedcba9876543210'));
    expect(fresh.attempts).toBe(1);
    expect(s.logs.join('\n')).toMatch(/CRC-32 check failed/);
    expect(transfersOf(s, 'IMG_000002.jpg').slice(-2).map((x) => x.start)).toEqual([0, 0]); // the bad copy was discarded
    expect(readFileSync(originalFile).equals(original)).toBe(true);
    const freshFile = /** @type {string} */ (s.library.filePath(fresh.key));
    expect(freshFile).not.toBe(originalFile);
    expect(readFileSync(freshFile).equals(photo1)).toBe(true);
  });

  it('a photo the card itself holds damaged (CRC ok, no JPEG end marker) is kept as an exact copy marked damaged', async () => {
    const s = await live({ mock: { photos: 0, videos: 0 } });
    const bytes = new Uint8Array(photo1.subarray(0, photo1.length >> 1)); // cut on the card: no EOI
    s.device.photos.push({ id: 1, name: 'IMG_000001.jpg', bytes });
    s.device.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 1, name: 'IMG_000001.jpg', sizeBytes: bytes.length, ...itemMeta({ bytes }, 'photo') } });
    const item = await journey.synced(s, key('photo', 1));
    expect(item).toMatchObject({ integrity: 'damaged', damagedReason: 'NoJpegEoi', attempts: 0, error: null, crc32: crcOf(bytes) });
    expect(Buffer.from(readFileSync(/** @type {string} */ (s.library.filePath(item.key)))).equals(Buffer.from(bytes))).toBe(true);
    expect(transfersOf(s, 'IMG_000001.jpg')).toHaveLength(1);
    expect(s.library.status()).toMatchObject({ photos: 1, damaged: 1, failed: 0 });
    expect(s.library.latest('photo', 5, { skipDamaged: true })).toEqual([]);
    expect(s.library.list({ integrity: 'damaged' }).items.map((i) => i.key)).toEqual([item.key]);
    expect(s.logs.join('\n')).toMatch(/IMG_000001\.jpg copied and verified .*CRC-32 ok.*damaged \(NoJpegEoi/);
  });

  it('a video the card itself holds damaged (CRC ok, too few valid frames) is kept as an exact copy marked damaged', async () => {
    const s = await live({ mock: { photos: 0, videos: 0 } });
    const bytes = buildAvi([...frameJpegs, ...frameJpegs], { width: 160, height: 120, microsPerFrame: 125000 });
    // 12 of 16 frames lose their JPEG start marker.
    let at = 224;
    for (let i = 0; i < 12; i++) {
      const len = new DataView(bytes.buffer).getUint32(at + 4, true);
      bytes[at + 8] = 0;
      at += 8 + len + (len & 1);
    }
    s.device.videos.push({ id: 1, name: 'VID_000001.avi', bytes });
    s.device.emit({ event: 'VIDEO_COMPLETE', video: { id: 1, name: 'VID_000001.avi', sizeBytes: bytes.length, ...itemMeta({ bytes }, 'video') } });
    const item = await journey.synced(s, key('video', 1));
    expect(item).toMatchObject({ integrity: 'damaged', damagedReason: 'TooFewValidFrames', damagedDetail: expect.stringMatching(/Only 4 of 16/), attempts: 0 });
    expect(Buffer.from(readFileSync(/** @type {string} */ (s.library.filePath(item.key)))).equals(Buffer.from(bytes))).toBe(true);
    expect(s.library.status().damaged).toBe(1);
    // Frame extraction refuses it (too few valid frames); no poster is made.
    const frames = await s.fetch(`/library/items/${encodeURIComponent(item.key)}/frames`);
    expect(frames.status).toBe(422);
    const res = await s.fetch(`/library/items?integrity=damaged`);
    expect((await res.json()).items.map((/** @type {any} */ i) => i.key)).toEqual([item.key]);
  });

  it('v1 (no CRC): a structure failure is retried from 0 a bounded number of times, then the entry fails with the reason', async () => {
    const s = await live({ mock: { apiVersion: 1, photos: 0, videos: 0 } });
    const bytes = new Uint8Array(photo1.subarray(0, photo1.length >> 1));
    s.device.photos.push({ id: 1, name: 'IMG_000001.jpg', bytes });
    s.device.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 1, name: 'IMG_000001.jpg', sizeBytes: bytes.length } });
    await eventually(() => s.library.list().items.some((i) => i.name === 'IMG_000001.jpg' && i.status === 'failed'), 8000);
    const item = /** @type {any} */ (s.library.list().items.find((i) => i.name === 'IMG_000001.jpg'));
    expect(item).toMatchObject({ attempts: 3, integrity: null, error: expect.stringMatching(/no end marker.*cannot be told apart/) });
    expect(transfersOf(s, 'IMG_000001.jpg').map((t) => t.start)).toEqual([0, 0, 0]);
    expect(s.library.filePath(item.key)).toBeNull();
    expect(filesIn(s.library.root).filter((f) => f.endsWith('.jpg'))).toEqual([]);
  });

  it('makes a poster of each video and serves it', async () => {
    const s = await live({ mock: { photos: 0, videos: 1 } });
    const video = await journey.synced(s, key('video', 1));
    const res = await s.fetch(`/library/items/${encodeURIComponent(video.key)}/poster`);
    expect(res.status).toBe(200);
    expect(res.headers.get('content-type')).toMatch(/image\/jpeg/);
    const jpeg = Buffer.from(await res.arrayBuffer());
    expect(jpeg.equals(Buffer.from(frameJpegs[0]))).toBe(true);
    expect(filesIn(path.join(s.stateDir, 'Media', 'posters')).filter((f) => f.endsWith('.jpg'))).toHaveLength(1);
    expect((await s.fetch(`/library/items/${encodeURIComponent(video.key)}/poster`)).status).toBe(200);
    expect((await s.fetch(`/library/items/nope/poster`)).status).toBe(404);
  });

  it('waits while the glasses are still starting (bootId null) instead of keying files under "nocard"', async () => {
    const device = createMockDevice();
    await device.listen();
    // Right after a boot: no status snapshot yet, so /api/info has cardId and bootId null.
    const { cardId, bootId } = device.identity;
    Object.assign(device.identity, { cardId: null, bootId: null });
    const s = await live({ device, library: { backoffMs: [50, 50, 50, 50, 50], startingRetryMs: 100 } });
    await sleep(300);
    expect(s.library.list().items).toHaveLength(0);
    expect(s.library.status().lastError ?? null).toBeNull();
    // The first snapshot is published: the next try lists under the real cardId.
    Object.assign(device.identity, { cardId, bootId });
    await eventually(() => s.library.status().photos === 3 && s.library.status().videos === 1, 8000);
    const keys = s.library.list().items.map((i) => i.key);
    expect(keys.every((k) => k.includes(`~${cardId}~`))).toBe(true);
    expect(keys.some((k) => k.includes('nocard'))).toBe(false);
  });

  it('IP changes, reconnects and gateway restarts create no duplicates', async () => {
    const device = createMockDevice();
    await device.listen();
    const s = await live({ device });
    await eventually(() => s.library.status().photos === 3 && s.library.status().videos === 1, 8000);
    const gets = mediaGets(s);

    // A new address (another DHCP lease): the same glasses keep their pairing.
    const port2 = await device.moveTo();
    await s.connect(port2);
    await eventually(() => s.session.state === 'live', 8000);
    expect(s.gateway.target?.port).toBe(port2);
    expect(JSON.parse(fs.readFileSync(path.join(s.stateDir, 'credential.json'), 'utf8'))).toMatchObject({ device: `127.0.0.1:${port2}`, deviceId: GLASSES });
    await s.post('/library/sync');
    // A dropped connection.
    device.dropClients();
    await eventually(() => s.session.reconnects >= 1 && s.session.state === 'live', 8000);
    await s.post('/library/sync');
    expect(mediaGets(s)).toBe(gets);
    expect(s.library.list().items).toHaveLength(4);

    // A gateway restart.
    await s.close({ keepDevice: true });
    stacks = stacks.filter((x) => x !== s);
    const again = await stack({ device, stateDir: s.stateDir });
    expect(await again.restoreBackground()).toBe(true);
    await eventually(() => again.session.state === 'live', 8000);
    await again.post('/library/sync');
    await sleep(200);
    expect(mediaGets(again)).toBe(gets);
    expect(again.library.list().items).toHaveLength(4);
  });

  it('keeps the queue across a restart and resumes the transfer with Range', async () => {
    const device = createMockDevice({ photos: 0, videos: 1 });
    await device.listen();
    const video = device.videos[0];
    device.state.interrupts.push({ afterBytes: 10_000, mode: 'stall' });
    const s = await live({ device });
    const k = key('video', 1);
    await eventually(() => (s.library.status().transfer?.bytes ?? 0) >= 10_000, 8000);
    expect(s.library.status().transfer).toMatchObject({ key: k, totalBytes: video.bytes.length, resumedFrom: 0 });
    await s.close({ keepDevice: true });
    stacks = stacks.filter((x) => x !== s);
    const index = JSON.parse(fs.readFileSync(path.join(s.stateDir, 'Media', 'library.json'), 'utf8'));
    expect(index.version).toBe(2);
    expect(index.items[k]).toMatchObject({ status: 'downloading', part: expect.stringMatching(/\.part$/) });
    await eventually(() => fs.statSync(path.join(s.stateDir, 'Media', index.items[k].part)).size === 10_000);

    const again = await stack({ device, stateDir: s.stateDir });
    expect(again.library.get(k)).toMatchObject({ status: 'pending', partBytes: 10_000 });
    expect(await again.restoreBackground()).toBe(true);
    await journey.synced(again, k);
    expect(transfersOf(again, 'VID_000001.avi').map((t) => [t.status, t.start])).toEqual([
      [200, 0],
      [206, 10_000],
    ]);
    expect(readFileSync(/** @type {string} */ (again.library.filePath(k))).equals(Buffer.from(video.bytes))).toBe(true);
  });

  it('pauses downloads while the glasses record and resumes afterwards', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    await eventually(() => s.library.status().photos === 1, 8000);
    const start = await s.fetch('/device/api/video/start', { method: 'POST', headers: { ...CSRF, ...s.auth, 'Content-Type': 'application/json' }, body: '{"durationMs":30000}' });
    expect(start.status).toBe(200);
    await eventually(() => s.session.recording === true);
    s.device.photos.push({ id: 2, name: 'IMG_000002.jpg', bytes: new Uint8Array(photo2) });
    s.device.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 2, name: 'IMG_000002.jpg', sizeBytes: photo2.length, ...itemMeta({ bytes: photo2 }, 'photo') } });
    await sleep(300);
    expect(transfersOf(s, 'IMG_000002.jpg')).toHaveLength(0);
    expect(s.library.status()).toMatchObject({ paused: 'recording', pending: 1 });
    expect((await overview(s)).device.recording).toBe(true);
    await s.fetch('/device/api/video/stop', { method: 'POST', headers: { ...CSRF, ...s.auth } });
    await journey.synced(s, key('photo', 2));
    await journey.synced(s, key('video', 1));
    expect(s.session.recording).toBe(false);
  });

  it('ensure() waits for a listing in progress (no false NotFound); waitSynced stops on an AbortSignal', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    await eventually(() => s.library.status().photos === 1, 8000);
    s.device.photos.push({ id: 2, name: 'IMG_000002.jpg', bytes: new Uint8Array(photo2) }); // no event
    void s.library.reconcile();
    expect(s.library.listing).toBe(true);
    expect(await s.library.ensure('photo', 2, { timeoutMs: 5000 })).toMatchObject({ key: key('photo', 2), status: 'synced' });

    s.device.photos.push({ id: 3, name: 'IMG_000003.jpg', bytes: new Uint8Array(photo1) });
    s.device.state.interrupts.push({ afterBytes: 100, mode: 'stall', name: 'IMG_000003.jpg' });
    const ac = new AbortController();
    const waiting = s.library.ensure('photo', 3, { timeoutMs: 10_000, signal: ac.signal });
    setTimeout(() => ac.abort(), 150);
    await expect(waiting).rejects.toMatchObject({ code: 'Cancelled' });
  });

  it('migrates 1.0 entries to the v2 key in place: no download, no move, the old index kept as .bak', async () => {
    const device = createMockDevice({ apiVersion: 1 });
    await device.listen();
    const first = await live({ device });
    await eventually(() => first.library.status().photos === 3 && first.library.status().videos === 1, 8000);
    await first.close({ keepDevice: true });
    stacks = stacks.filter((x) => x !== first);
    // Make it the 1.0 index of the same glasses under visionx.local.
    const indexFile = path.join(first.stateDir, 'Media', 'library.json');
    const v1 = JSON.parse(fs.readFileSync(indexFile, 'utf8'));
    v1.version = 1;
    /** @type {Record<string, any>} */
    const items = {};
    for (const it of Object.values(v1.items).map((x) => /** @type {any} */ (x))) {
      const k = `visionx.local~${it.kind}~${it.name}~${it.sizeBytes}`;
      items[k] = { key: k, kind: it.kind, device: 'visionx.local', deviceId: it.deviceId, name: it.name, sizeBytes: it.sizeBytes, status: it.status, firstSeenAt: it.firstSeenAt, syncedAt: it.syncedAt, sha256: it.sha256, attempts: 0, error: null, video: it.video, file: it.file };
    }
    v1.items = items;
    const v1Text = JSON.stringify(v1);
    fs.writeFileSync(indexFile, v1Text);
    const filesBefore = Object.fromEntries(Object.values(items).map((it) => [it.name, it.file]));

    device.setApiVersion(2); // firmware 1.5.0
    const gets = mediaGets(first);
    const s = await stack({ device, stateDir: first.stateDir });
    expect(fs.readFileSync(`${indexFile}.bak`, 'utf8')).toBe(v1Text);
    expect(await s.restoreBackground()).toBe(true);
    await eventually(() => s.library.list().items.every((i) => i.key.startsWith(GLASSES)), 8000);
    expect(mediaGets(s)).toBe(gets);
    expect(s.library.list().items).toHaveLength(4);
    for (const it of s.library.list().items) {
      expect(it.legacyKey).toBe(`visionx.local~${it.kind}~${it.name}~${it.sizeBytes}`);
      expect(path.relative(path.join(s.stateDir, 'Media'), /** @type {string} */ (s.library.filePath(it.key)))).toBe(filesBefore[it.name]);
      expect(s.library.get(/** @type {string} */ (it.legacyKey))?.key).toBe(it.key); // old links still work
    }
    // The pairing made with 1.x firmware learns the deviceId.
    await eventually(() => JSON.parse(fs.readFileSync(path.join(s.stateDir, 'credential.json'), 'utf8')).deviceId === GLASSES);
  });

  it('v1 firmware: reduced mode with a warning, no CRC, no Range, address keys', async () => {
    const s = await live({ mock: { apiVersion: 1 } });
    await eventually(() => s.library.status().photos === 3 && s.library.status().videos === 1, 8000);
    const ov = await overview(s);
    expect(ov.device).toMatchObject({ apiVersion: 1, protocol: 'v1', deviceId: null, warning: expect.stringMatching(/reduced mode/) });
    expect(ov.library).toMatchObject({ mode: 'v1', warning: expect.stringMatching(/reduced mode/) });
    expect(s.library.list().items.every((i) => i.key.startsWith(`127.0.0.1-${s.devicePort}~`) && i.crc32 === null)).toBe(true);
    s.device.state.interrupts.push({ afterBytes: 1000, mode: 'cut' });
    s.device.photos.push({ id: 4, name: 'IMG_000004.jpg', bytes: new Uint8Array(photo2) });
    s.device.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 4, name: 'IMG_000004.jpg', sizeBytes: photo2.length } });
    await eventually(() => s.library.status().photos === 4, 8000);
    expect(s.device.state.requests.some((r) => r.headers.range !== undefined || r.path.includes('after='))).toBe(false);
    expect(transfersOf(s, 'IMG_000004.jpg').map((t) => t.start)).toEqual([0, 0]);
  });
});

describe('device status cache', () => {
  it('polls /api/status while live, skips while a transfer is in flight, and shows it in the overview', async () => {
    const s = await live({ mock: { photos: 0, videos: 0 }, sessionOptions: { statusPollMs: 100 } });
    await eventually(() => s.session.statusCache !== null);
    const ov = await overview(s);
    expect(ov.device.status).toMatchObject({
      live: true,
      state: 'Idle',
      firmware: '1.5.0-dev',
      wifi: { connected: true, ssid: 'MockNet' },
      storage: { state: 'Ready', cardId: CARD },
      camera: { state: 'Ready' },
      display: { state: 'Ready', panelFound: true },
      recording: { active: false },
      diagnostics: { internalHeapFreeBytes: 182000, loopStalls: 0, stackFreeBytes: { ble: null } },
    });
    expect(JSON.stringify(ov)).not.toContain(s.device.token);
    const polls = () => s.device.state.requests.filter((r) => r.path === '/api/status').length;
    await eventually(() => polls() >= 3);
    // A stalled download: no status request goes out meanwhile.
    s.device.state.interrupts.push({ afterBytes: 100, mode: 'stall' });
    s.device.photos.push({ id: 1, name: 'IMG_000001.jpg', bytes: new Uint8Array(photo1) });
    s.device.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 1, name: 'IMG_000001.jpg', sizeBytes: photo1.length, ...itemMeta({ bytes: photo1 }, 'photo') } });
    await eventually(() => s.library.status().transfer !== null);
    await sleep(150);
    const during = polls();
    await sleep(500);
    expect(polls()).toBe(during);
  });
});

describe('pairing', () => {
  it('asks the glasses to show their code (default address handling, 202/429/409/503/501)', async () => {
    const s = await stack();
    const r = await s.post('/gateway/pair/request', { host: s.deviceHost });
    expect(r.status).toBe(202);
    const body = await r.json();
    expect(body).toMatchObject({ shown: true, shownForMs: 60000, device: { host: s.deviceHost } });
    expect(JSON.stringify(body)).not.toContain(s.device.token);
    expect(s.device.state.pairShows).toBe(1);
    const again = await s.post('/gateway/pair/request', {});
    expect(again.status).toBe(429);
    expect(again.headers.get('retry-after')).toMatch(/^\d+$/);
    expect((await again.json()).error).toMatchObject({ code: 'TooSoon', retryAfterS: expect.any(Number) });
    s.device.state.pairShownAt = 0;
    s.device.state.deviceState = 'Recording';
    expect((await (await s.post('/gateway/pair/request', {})).json()).error.code).toBe('DeviceBusy');
    s.device.state.deviceState = 'Idle';
    s.device.state.noPairingCode = true;
    const none = await s.post('/gateway/pair/request', {});
    expect(none.status).toBe(503);
    expect((await none.json()).error.code).toBe('NotPaired');
    s.device.setApiVersion(1);
    expect((await s.post('/gateway/pair/request', {})).status).toBe(501);
  });

  it('uses visionx.local when no address is given, and re-resolves before every reconnect', async () => {
    /** @type {string[]} */
    const asked = [];
    const g = new DeviceGateway({ allowLoopbackDevice: false, deviceAllowlist: [] });
    await expect(g.connect('', async (host) => (asked.push(host), Promise.reject(new Error('not found'))))).rejects.toMatchObject({ code: 'NameNotFound' });
    expect(asked).toEqual(['visionx.local']);
    const s = await live();
    const spy = vi.spyOn(s.gateway, 'refreshAddress');
    s.device.dropClients();
    await eventually(() => s.session.reconnects >= 1 && s.session.state === 'live', 8000);
    expect(spy).toHaveBeenCalled();
  });

  it('moves the pairing code from credential.json into the Keychain, and a restart reconnects without pairing again', async () => {
    /** @type {Map<string, string>} */
    const items = new Map();
    /** @type {Array<{ args: string[], stdin?: string }>} */
    const runs = [];
    /** @type {import('../server/ai/credentials.js').SecurityRunner} */
    const run = async (args, stdin) => {
      runs.push({ args, stdin });
      if (args[0] === '-i') {
        const m = /-a "([\w-]+)".* -w "([^"]+)"/.exec(stdin ?? '');
        if (m) items.set(m[1], m[2]);
        return { code: 0, stdout: '' };
      }
      const account = args[args.indexOf('-a') + 1];
      if (args[0] === 'find-generic-password') return items.has(account) ? { code: 0, stdout: `${items.get(account)}\n` } : { code: 44, stdout: '' };
      if (args[0] === 'delete-generic-password') return items.delete(account) ? { code: 0, stdout: '' } : { code: 44, stdout: '' };
      return { code: 1, stdout: '' };
    };
    const device = createMockDevice();
    const port = await device.listen();
    const stateDir = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-test-'));
    const legacy = path.join(stateDir, 'credential.json');
    fs.writeFileSync(legacy, JSON.stringify({ device: `127.0.0.1:${port}`, code: device.token }), { mode: 0o600 });

    const s = await stack({ device, stateDir, pairingKeychain: keychainStore({ run }) });
    await s.pairing.ready;
    expect(fs.existsSync(legacy)).toBe(false);
    expect(items.get('visionx-pairing')).toBe(device.token);
    const meta = fs.readFileSync(path.join(stateDir, 'pairing.json'), 'utf8');
    expect(meta).not.toContain(device.token);
    expect(fs.statSync(path.join(stateDir, 'pairing.json')).mode & 0o777).toBe(0o600);
    for (const r of runs) expect(r.args.join(' ')).not.toContain(device.token);
    expect(await s.restoreBackground()).toBe(true);
    await eventually(() => s.session.state === 'live');
    await eventually(() => JSON.parse(fs.readFileSync(path.join(stateDir, 'pairing.json'), 'utf8')).deviceId === GLASSES);
    expect(s.logs.join('\n')).not.toContain(device.token);

    // Restart: a new gateway process, same Keychain.
    await s.close({ keepDevice: true });
    stacks = stacks.filter((x) => x !== s);
    const again = await stack({ device, stateDir, pairingKeychain: keychainStore({ run }) });
    expect(await again.restoreBackground()).toBe(true);
    await eventually(() => again.session.state === 'live');
    expect((await overview(again)).deviceAuth).toMatchObject({ remembered: true, background: true });
    // Disconnect forgets it everywhere.
    expect((await again.post('/gateway/disconnect')).status).toBe(200);
    await eventually(() => !items.has('visionx-pairing'));
    expect(fs.existsSync(path.join(stateDir, 'pairing.json'))).toBe(false);
  });

  it('keeps credential.json (0600) when the Keychain cannot be read back', async () => {
    const device = createMockDevice();
    const port = await device.listen();
    const stateDir = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-test-'));
    const legacy = path.join(stateDir, 'credential.json');
    fs.writeFileSync(legacy, JSON.stringify({ device: `127.0.0.1:${port}`, code: device.token }), { mode: 0o600 });
    const broken = keychainStore({ run: async () => ({ code: 0, stdout: 'something else\n' }) });
    const s = await stack({ device, stateDir, pairingKeychain: broken });
    await s.pairing.ready;
    expect(fs.existsSync(legacy)).toBe(true);
    expect(s.logs.join('\n')).toMatch(/stays in credential\.json/);
    expect(await s.restoreBackground()).toBe(true);
    await eventually(() => s.session.state === 'live');
  });

  it('never sends the remembered code to other glasses at the same address', async () => {
    const device = createMockDevice();
    await device.listen();
    const first = await live({ device });
    await first.close({ keepDevice: true });
    stacks = stacks.filter((x) => x !== first);
    device.identity.deviceId = 'vx-ffffffffffff'; // other glasses got this address
    const before = device.state.requests.length;
    const s = await stack({ device, stateDir: first.stateDir });
    expect(await s.restoreBackground()).toBe(false);
    expect((await overview(s)).device.wrongDevice).toMatchObject({ expected: GLASSES, found: 'vx-ffffffffffff' });
    const restore = await (await s.post('/gateway/pairing/restore')).json();
    expect(restore).toEqual({ remembered: true, device: s.deviceHost, reachable: true, wrongDevice: true });
    await sleep(500); // the restore retries meanwhile
    expect(device.state.requests.slice(before).some((r) => r.headers.authorization !== undefined)).toBe(false);
    expect(device.state.wsClients.size).toBe(0);
    // The paired glasses are back: the gateway resumes on its own.
    device.identity.deviceId = GLASSES;
    await eventually(() => s.session.state === 'live', 4000);
  });

  it('a live session that finds other glasses after a reconnect stops sending the code', async () => {
    const s = await live();
    await eventually(() => s.library.status().photos === 3 && s.library.status().videos === 1, 8000);
    s.device.identity.deviceId = 'vx-ffffffffffff';
    const before = s.device.state.requests.length;
    s.device.dropClients();
    await eventually(() => s.session.state === 'wrongDevice', 4000);
    expect(s.library.status().paused).toBe('wrongDevice');
    const proxied = await s.fetch('/device/api/status', { headers: s.auth });
    expect(proxied.status).toBe(409);
    expect((await proxied.json()).error.code).toBe('WrongDevice');
    expect(s.device.state.requests.slice(before).some((r) => r.headers.authorization !== undefined)).toBe(false);
    expect((await overview(s)).device.wrongDevice).toMatchObject({ expected: GLASSES, found: 'vx-ffffffffffff' });
    s.device.identity.deviceId = GLASSES;
    await eventually(() => s.session.state === 'live', 4000);
  });
});

// ---- LAN access guards ------------------------------------------------------------
//
// Every other test talks to the gateway over loopback. Two ways to be a phone:
// - real: the gateway listens on all interfaces (LAN mode) and the test
//   connects to this computer's private LAN address, so the TCP peer is that
//   address, not loopback (skipped when the computer has no LAN address);
// - seam: the injected `peerAddress` (test-only dependency of createServer,
//   not reachable through configuration or HTTP in production) reports a LAN
//   address for requests marked by the test.
const LAN_IP = lanAddresses()[0] ?? null;

/** @param {'real' | 'seam'} how @param {Parameters<typeof startStack>[0]} [options] */
async function lanStack(how, options = {}) {
  const s =
    how === 'real'
      ? await stack({ ...options, config: { access: 'lan' }, listenHost: '0.0.0.0' })
      : await stack({ ...options, peerAddress: (req) => (req.headers['x-test-peer'] === 'lan' ? '192.168.1.50' : req.socket.remoteAddress) });
  const base = how === 'real' ? `http://${LAN_IP}:${s.port}` : s.base;
  /** @param {string} p @param {RequestInit} [init] */
  const phone = (p, init = {}) =>
    fetch(base + p, { ...init, headers: { ...(how === 'seam' ? { 'x-test-peer': 'lan' } : {}), ...(/** @type {Record<string, string>} */ (init.headers ?? {})) } });
  /** @param {string} p @param {Record<string, string>} [headers] */
  const phonePost = (p, headers = {}, body = {}) => phone(p, { method: 'POST', headers: { ...CSRF, 'Content-Type': 'application/json', ...headers }, body: JSON.stringify(body) });
  return { s, phone, phonePost };
}

describe.each(/** @type {Array<'real' | 'seam'>} */ (['real', 'seam']))('LAN access guards (%s phone)', (how) => {
  it.skipIf(how === 'real' && !LAN_IP)('connect/disconnect need the pairing code from the LAN; the overview hides answers and status from unpaired phones', async () => {
    const { s, phone, phonePost } = await lanStack(how, { sessionOptions: { statusPollMs: 100 } });
    s.gemini.answer = 'SUMMARY: A private summary.\n\nA private answer text.';
    // Unpaired phone: cannot choose the glasses.
    const denied = await phonePost('/gateway/connect', {}, { host: s.deviceHost });
    expect(denied.status).toBe(401);
    expect(s.gateway.target).toBeNull();
    // This computer connects and pairs; a job produces an answer.
    await s.connect();
    expect((await s.post('/gateway/background', { enabled: true }, s.auth)).status).toBe(200);
    await eventually(() => s.session.state === 'live' && s.session.statusCache !== null);
    await eventually(() => s.library.status().photos === 3, 8000);
    s.device.longPress();
    await eventually(() => s.jobs.status().lastJob?.state === 'done', 8000);

    const local = await overview(s);
    expect(local.ai.lastJob.answerPreview).toBe('A private answer text.');
    expect(local.device.status).not.toBeNull();
    const unpaired = await (await phone('/gateway/overview')).json();
    expect(unpaired.ai.lastJob.answerPreview).toBeNull();
    expect(unpaired.ai.lastJob.summary).toBeNull();
    expect(unpaired.device.status).toBeNull();
    expect(JSON.stringify(unpaired)).not.toMatch(/A private (answer|summary)/);
    const paired = await (await phone('/gateway/overview', { headers: s.auth })).json();
    expect(paired.ai.lastJob.answerPreview).toBe('A private answer text.');
    expect(paired.device.status).toMatchObject({ state: 'Idle' });

    // Disconnect: refused without the code, allowed with it.
    expect((await phonePost('/gateway/disconnect')).status).toBe(401);
    expect(s.gateway.target).not.toBeNull();
    expect((await phonePost('/gateway/connect', s.auth, { host: s.deviceHost })).status).toBe(200);
    expect((await phonePost('/gateway/disconnect', s.auth)).status).toBe(200);
    expect(s.gateway.target).toBeNull();
    // The remembered pairing stays this-computer-only; choosing glasses for pair/request too.
    expect((await phonePost('/gateway/pairing/restore')).status).toBe(403);
    expect((await phonePost('/gateway/pair/request', {}, { host: s.deviceHost })).status).toBe(401);
  });
});
