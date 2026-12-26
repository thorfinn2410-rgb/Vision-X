// @ts-check
// The Mac media library against the MOCK device (synthetic media, not the
// glasses): sync, dedupe, retry, low space, tombstones, collisions, routes.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { readFileSync } from 'node:fs';
import { afterEach, describe, expect, it } from 'vitest';
import { createMockDevice } from '../mock/mockDevice.js';
import { defaultThumbnailer, jpegSize } from '../server/media/thumbnail.js';
import { CSRF, eventually, startStack } from './helpers.js';

const photo1 = readFileSync(new URL('../mock/fixtures/photo-1.jpg', import.meta.url));
const photo2 = readFileSync(new URL('../mock/fixtures/photo-2.jpg', import.meta.url));

/** @type {Array<Awaited<ReturnType<typeof startStack>>>} */
let stacks = [];
afterEach(async () => {
  for (const s of stacks.reverse()) await s.close().catch(() => {});
  stacks = [];
});

/** @param {Parameters<typeof startStack>[0]} [options] */
async function live(options) {
  const s = await startStack({ library: { backoffMs: [50, 50, 50, 50, 50] }, ...options });
  stacks.push(s);
  await s.connect();
  const res = await s.post('/gateway/background', { enabled: true }, s.auth);
  expect(res.status).toBe(200);
  await eventually(() => s.session.state === 'live');
  return s;
}

/** @param {Awaited<ReturnType<typeof startStack>>} s */
const mediaGets = (s) => s.device.state.requests.filter((r) => r.method === 'GET' && /^\/api\/(photos|videos)\/\d+/.test(r.path)).length;

describe('media library sync', () => {
  it('copies every photo and video, verified, and never deletes from the card', async () => {
    const s = await live();
    await eventually(() => s.library.status().photos === 3 && s.library.status().videos === 1, 8000);
    const items = s.library.list().items;
    expect(items).toHaveLength(4);
    for (const item of items) {
      expect(item).toMatchObject({ status: 'synced', attempts: 0, error: null });
      expect(item.sha256).toMatch(/^[0-9a-f]{64}$/);
      const file = /** @type {string} */ (s.library.filePath(item.key));
      expect(fs.statSync(file).size).toBe(item.sizeBytes);
    }
    const p1 = s.library.list({ q: 'IMG_000001' }).items[0];
    expect(readFileSync(/** @type {string} */ (s.library.filePath(p1.key))).equals(photo1)).toBe(true);
    expect(s.library.list({ kind: 'video' }).items[0].video).toMatchObject({ frames: 16, durationMs: 2000 });
    expect(s.device.state.requests.some((r) => r.method === 'DELETE')).toBe(false);
    const indexFile = path.join(s.stateDir, 'Media', 'library.json');
    await eventually(() => fs.existsSync(indexFile)); // saved shortly after changes
    const index = fs.readFileSync(indexFile, 'utf8');
    expect(index).not.toContain(s.device.token);
    expect(fs.readdirSync(path.join(s.stateDir, 'Media', 'photos'), { recursive: true }).some((f) => String(f).endsWith('.part'))).toBe(false);
  });

  it('does not download again after a restart (no duplicates)', async () => {
    const device = createMockDevice();
    await device.listen();
    const first = await live({ device });
    await eventually(() => first.library.status().photos === 3 && first.library.status().videos === 1, 8000);
    await first.close({ keepDevice: true });
    stacks = stacks.filter((x) => x !== first);
    const before = device.state.requests.length;
    const second = await live({ device, stateDir: first.stateDir });
    await eventually(() => second.library.status().lastSyncAt !== null, 8000);
    const later = device.state.requests.slice(before);
    expect(later.filter((r) => /^\/api\/(photos|videos)\/\d+/.test(r.path))).toHaveLength(0);
    expect(second.library.list().items).toHaveLength(4);
  });

  it('queues a new capture at once and retries a failed download', async () => {
    const s = await live();
    await eventually(() => s.library.status().photos === 3, 8000);
    s.device.state.failMediaCount = 2;
    s.device.photos.push({ id: 4, name: 'IMG_000004.jpg', bytes: new Uint8Array(photo2) });
    s.device.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 4, name: 'IMG_000004.jpg', sizeBytes: photo2.length } });
    await eventually(() => s.library.status().photos === 4, 8000);
    const item = s.library.list({ q: 'IMG_000004' }).items[0];
    expect(item.attempts).toBe(2); // two failures, then the copy
    expect(item.status).toBe('synced');
  });

  it('never marks an incomplete file as synced; gives up after 5 tries until a manual retry', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    // The listed size does not match what arrives:
    s.device.state.truncateMedia.add('IMG_000002.jpg');
    s.device.photos.push({ id: 2, name: 'IMG_000002.jpg', bytes: new Uint8Array(photo2) });
    s.device.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 2, name: 'IMG_000002.jpg', sizeBytes: photo2.length } });
    await eventually(() => s.library.list({ q: 'IMG_000002' }).items[0]?.status === 'failed', 8000);
    const failed = s.library.list({ q: 'IMG_000002' }).items[0];
    expect(failed.attempts).toBe(5);
    expect(failed.error).toMatch(/bytes/);
    expect(s.library.filePath(failed.key)).toBeNull();
    s.device.state.truncateMedia.clear();
    const r = await s.post(`/library/items/${encodeURIComponent(failed.key)}/retry`);
    expect(r.status).toBe(200);
    await eventually(() => s.library.get(failed.key)?.status === 'synced', 8000);
  });

  it('pauses on low disk space instead of filling the Mac', async () => {
    const s = await live({ library: { freeBytes: () => 100 * 1024 * 1024, backoffMs: [50] } });
    await eventually(() => s.library.status().lowSpace === true, 8000);
    expect(s.library.status().photos).toBe(0);
    expect(s.library.status().lastError).toMatch(/too little free space/);
    expect(mediaGets(s)).toBe(0);
  });

  it('deleting removes only the Mac copy and is not undone by the next sync', async () => {
    const s = await live();
    await eventually(() => s.library.status().photos === 3, 8000);
    const item = s.library.list({ q: 'IMG_000002' }).items[0];
    const file = /** @type {string} */ (s.library.filePath(item.key));
    const del = await s.fetch(`/library/items/${encodeURIComponent(item.key)}`, { method: 'DELETE', headers: { 'X-VisionX-Request': '1' } });
    expect(del.status).toBe(200);
    expect((await del.json()).status).toBe('removed');
    expect(fs.existsSync(file)).toBe(false);
    expect(s.device.photos.some((p) => p.id === 2)).toBe(true); // the card keeps it
    const gets = mediaGets(s);
    await s.post('/library/sync');
    await new Promise((r) => setTimeout(r, 200));
    expect(s.library.get(item.key)?.status).toBe('removed');
    expect(mediaGets(s)).toBe(gets);
    await s.post(`/library/items/${encodeURIComponent(item.key)}/retry`);
    await eventually(() => s.library.get(item.key)?.status === 'synced', 8000);
  });

  it('a reformatted card that reuses a number gives a new item, never an overwrite', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    await eventually(() => s.library.status().photos === 1, 8000);
    const old = s.library.list().items[0];
    const oldFile = /** @type {string} */ (s.library.filePath(old.key));
    // Reformatted: a new card id (v2), same name, different content and size:
    s.device.identity.cardId = 'fedcba9876543210';
    s.device.photos[0] = { id: 1, name: 'IMG_000001.jpg', bytes: new Uint8Array(photo2) };
    await s.post('/library/sync');
    await eventually(() => s.library.status().photos === 2, 8000);
    const fresh = /** @type {any} */ (s.library.list().items.find((i) => i.key !== old.key));
    const freshFile = /** @type {string} */ (s.library.filePath(fresh.key));
    expect(freshFile).not.toBe(oldFile);
    expect(path.basename(freshFile)).toBe(`IMG_000001-${photo2.length}.jpg`);
    expect(readFileSync(oldFile).equals(photo1)).toBe(true);
    expect(readFileSync(freshFile).equals(photo2)).toBe(true);
    expect(fresh.key).toBe('vx-0a1b2c3d4e5f~fedcba9876543210~photo~1');
  });

  it('v1 firmware: a reformatted card that reuses a number gives a new item (name and size key)', async () => {
    const s = await live({ mock: { photos: 1, videos: 0, apiVersion: 1 } });
    await eventually(() => s.library.status().photos === 1, 8000);
    const old = s.library.list().items[0];
    const oldFile = /** @type {string} */ (s.library.filePath(old.key));
    s.device.photos[0] = { id: 1, name: 'IMG_000001.jpg', bytes: new Uint8Array(photo2) };
    await s.post('/library/sync');
    await eventually(() => s.library.status().photos === 2, 8000);
    const fresh = /** @type {any} */ (s.library.list().items.find((i) => i.key !== old.key));
    expect(path.basename(/** @type {string} */ (s.library.filePath(fresh.key)))).toBe(`IMG_000001-${photo2.length}.jpg`);
    expect(readFileSync(oldFile).equals(photo1)).toBe(true);
  });
});

describe('library routes', () => {
  it('serves files with Range, video frames, and refuses other sites', async () => {
    const s = await live();
    await eventually(() => s.library.status().photos === 3 && s.library.status().videos === 1, 8000);
    const p1 = s.library.list({ q: 'IMG_000001' }).items[0];
    const part = await s.fetch(`/library/items/${encodeURIComponent(p1.key)}/file`, { headers: { Range: 'bytes=0-9' } });
    expect(part.status).toBe(206);
    expect(Buffer.from(await part.arrayBuffer()).equals(photo1.subarray(0, 10))).toBe(true);
    const video = s.library.list({ kind: 'video' }).items[0];
    const fr = await (await s.fetch(`/library/items/${encodeURIComponent(video.key)}/frames?count=4`)).json();
    expect(fr).toMatchObject({ totalFrames: 16, durationMs: 2000, width: 160, height: 120 });
    expect(fr.frames.map((/** @type {any} */ f) => f.index)).toEqual([0, 5, 10, 15]);
    expect(fr.frames[0].dataUrl).toMatch(/^data:image\/jpeg;base64,\/9j\//);
    const cross = await s.fetch('/library/items', { headers: { 'Sec-Fetch-Site': 'cross-site' } });
    expect(cross.status).toBe(403);
    expect((await s.fetch('/library/items/nope')).status).toBe(404);
    const st = await (await s.fetch('/library/status')).json();
    expect(st).toMatchObject({ photos: 3, videos: 1, failed: 0 });
  });
});

describe('library routes for the website grid', () => {
  it('sorts newest or oldest first and serves small thumbnails (video posters, scaled photos), never the full photo', async () => {
    /** @type {string[]} */
    const made = [];
    const s = await live({
      library: {
        backoffMs: [50, 50, 50, 50, 50],
        // A stand-in for sips: writes a marker file instead of scaling.
        thumbnailer: async (src, dest) => {
          made.push(src);
          fs.writeFileSync(dest, Buffer.from([0xff, 0xd8, 0xff, 0xd9]));
        },
      },
    });
    await eventually(() => s.library.status().photos === 3 && s.library.status().videos === 1, 8000);
    const names = async (/** @type {string} */ order) =>
      (await (await s.fetch(`/library/items?kind=photo&order=${order}`)).json()).items.map((/** @type {any} */ i) => i.name);
    expect(await names('newest')).toEqual(['IMG_000003.jpg', 'IMG_000002.jpg', 'IMG_000001.jpg']);
    expect(await names('oldest')).toEqual(['IMG_000001.jpg', 'IMG_000002.jpg', 'IMG_000003.jpg']);

    const p1 = s.library.list({ q: 'IMG_000001' }).items[0];
    const thumb = await s.fetch(`/library/items/${encodeURIComponent(p1.key)}/thumb`);
    expect(thumb.status).toBe(200);
    expect(thumb.headers.get('content-type')).toMatch(/image\/jpeg/);
    expect(Buffer.from(await thumb.arrayBuffer())).toEqual(Buffer.from([0xff, 0xd8, 0xff, 0xd9])); // the 320x240 fixture is scaled (> 256 px)
    await s.fetch(`/library/items/${encodeURIComponent(p1.key)}/thumb`);
    expect(made).toHaveLength(1); // cached
    const video = s.library.list({ kind: 'video' }).items[0];
    const poster = await s.fetch(`/library/items/${encodeURIComponent(video.key)}/thumb`);
    expect(poster.status).toBe(200);
    expect(Buffer.from(await poster.arrayBuffer()).subarray(0, 2)).toEqual(Buffer.from([0xff, 0xd8]));

    // Deleting the Mac copy removes its thumbnail too.
    await s.fetch(`/library/items/${encodeURIComponent(p1.key)}`, { method: 'DELETE', headers: CSRF });
    expect((await s.fetch(`/library/items/${encodeURIComponent(p1.key)}/thumb`)).status).toBe(404);
    expect(fs.readdirSync(path.join(s.stateDir, 'Media', 'thumbs'))).toHaveLength(0);
  });

  it('without a thumbnailer (not macOS) says so instead of serving the full photo', async () => {
    const s = await live({ library: { backoffMs: [50, 50, 50, 50, 50], thumbnailer: null } });
    await eventually(() => s.library.status().photos === 3, 8000);
    const p1 = s.library.list({ q: 'IMG_000001' }).items[0];
    const r = await s.fetch(`/library/items/${encodeURIComponent(p1.key)}/thumb`);
    expect(r.status).toBe(501);
    expect((await r.json()).error.code).toBe('NoThumbnail');
  });

  it.runIf(process.platform === 'darwin')('scales a photo with sips to at most 256 px', async () => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-thumb-'));
    try {
      const make = /** @type {import('../server/media/thumbnail.js').Thumbnailer} */ (defaultThumbnailer());
      fs.writeFileSync(path.join(dir, 'in.jpg'), photo1);
      await make(path.join(dir, 'in.jpg'), path.join(dir, 'out.jpg'));
      expect(jpegSize(photo1)).toEqual({ width: 320, height: 240 });
      expect(jpegSize(fs.readFileSync(path.join(dir, 'out.jpg')))).toEqual({ width: 256, height: 192 });
    } finally {
      fs.rmSync(dir, { recursive: true, force: true });
    }
  });
});

describe('gateway overview and pairing restore', () => {
  it('reports each layer separately and gives this computer the remembered pairing', async () => {
    const s = await live();
    const health = await (await s.fetch('/gateway/health')).json();
    expect(health).toMatchObject({ ok: true });
    const ov = await (await s.fetch('/gateway/overview')).json();
    expect(ov.gateway.ok).toBe(true);
    expect(ov.device).toMatchObject({ selected: true, reachable: true, host: s.deviceHost });
    expect(ov.deviceAuth).toMatchObject({ state: 'live', paired: true, remembered: true, background: true });
    expect(ov.ai).toMatchObject({ provider: 'gemini', providerLabel: 'Google Gemini', model: 'gemini-4-hydrogen', configured: true });
    expect(ov.library).toMatchObject({ damaged: 0 });
    expect(JSON.stringify(ov)).not.toContain(s.device.token);

    const restored = await (await s.post('/gateway/pairing/restore')).json();
    expect(restored).toMatchObject({ remembered: true, device: s.deviceHost, code: s.device.token, reachable: true });
    expect(s.logs.join('\n')).not.toContain(s.device.token);
    const noCsrf = await s.fetch('/gateway/pairing/restore', { method: 'POST' });
    expect(noCsrf.status).toBeGreaterThanOrEqual(400);
  });

  it('says nothing is remembered on a fresh start', async () => {
    const s = await startStack();
    stacks.push(s);
    const r = await (await s.post('/gateway/pairing/restore')).json();
    expect(r).toEqual({ remembered: false });
    const ov = await (await s.fetch('/gateway/overview')).json();
    expect(ov.device).toMatchObject({ selected: false, reachable: null });
  });
});
