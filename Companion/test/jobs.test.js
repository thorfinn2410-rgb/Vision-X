// @ts-check
// The AI job lifecycle against the MOCK glasses (v2) and the FAKE Gemini API
// (scripts/fake-gemini.mjs): media selection, duplicate long presses,
// cancellation, timeouts, failure journeys and OLED delivery. No request
// reaches Google and no real key is used.

import { readFileSync } from 'node:fs';
import { afterEach, describe, expect, it } from 'vitest';
import { errorBody } from '../scripts/fake-gemini.mjs';
import { itemMeta } from '../mock/mockDevice.js';
import { ALREADY_ANALYSING } from '../server/ai/jobs.js';
import { eventually, startStack } from './helpers.js';

const photo1 = readFileSync(new URL('../mock/fixtures/photo-1.jpg', import.meta.url));
const GLASSES = 'vx-0a1b2c3d4e5f';
const CARD = '0123456789abcdef';
const key = (/** @type {string} */ kind, /** @type {number} */ id) => `${GLASSES}~${CARD}~${kind}~${id}`;

/** @type {Array<Awaited<ReturnType<typeof startStack>>>} */
let stacks = [];
afterEach(async () => {
  for (const s of stacks.reverse()) {
    for (const r of s.device.state.stalled.splice(0)) r.destroy();
    await s.close().catch(() => {});
  }
  stacks = [];
});

/** Connected, paired, live, and the card's media synced. @param {Parameters<typeof startStack>[0]} [options] */
async function live(options = {}) {
  const s = await startStack({ library: { backoffMs: [50, 50, 50, 50, 50] }, ...options });
  stacks.push(s);
  await s.connect();
  expect((await s.post('/gateway/background', { enabled: true }, s.auth)).status).toBe(200);
  await eventually(() => s.session.state === 'live');
  const want = (options.mock?.photos ?? 3) + (options.mock?.videos ?? 1);
  await eventually(() => s.library.list().items.filter((i) => i.status === 'synced').length === want, 8000);
  return s;
}

/** @param {Awaited<ReturnType<typeof startStack>>} s */
const newest = (s) => /** @type {import('../server/ai/jobs.js').Job} */ (s.jobs.get(s.jobs.list().jobs[0].id));
/** @param {Awaited<ReturnType<typeof startStack>>} s @param {string} state */
async function settled(s, state, ms = 8000) {
  await eventually(() => s.jobs.list().jobs[0]?.state === state, ms);
  return newest(s);
}
/** The OLED texts the glasses accepted. @param {Awaited<ReturnType<typeof startStack>>} s */
const displays = (s) => s.device.state.displayRequests;

describe('media selection', () => {
  it('manual (one use) beats the prompt override, which beats the global default', async () => {
    const s = await live();
    // 1. Default: Scene has no overrides → 3 photos + the video (8 sampled frames).
    s.device.longPress();
    let job = await settled(s, 'done');
    expect(job).toMatchObject({ selectionSource: 'default', mediaRule: { photos: 3, video: true, frames: 8 }, promptId: 'scene' });
    expect(job.media.map((m) => m.kind)).toEqual(['photo', 'photo', 'photo', 'video']);
    expect(s.gemini.generations.at(-1)?.images).toHaveLength(3 + 8);

    // 2. The prompt's override: Read Text uses photos only.
    expect((await s.post('/ai/prompts/active', { id: 'read-text' })).status).toBe(200);
    s.device.longPress();
    await eventually(() => s.jobs.list().jobs.length === 2 && s.jobs.list().jobs[0].state === 'done', 8000);
    job = newest(s);
    expect(job).toMatchObject({ selectionSource: 'profile', mediaRule: { photos: 3, video: false, frames: 8 } });
    expect(job.media.every((m) => m.kind === 'photo')).toBe(true);

    // 3. A manual selection wins once, then is cleared.
    expect((await s.fetch('/ai/selection', { method: 'PUT', headers: { 'Content-Type': 'application/json', 'X-VisionX-Request': '1' }, body: JSON.stringify({ keys: [key('photo', 1)] }) })).status).toBe(200);
    expect((await (await s.fetch('/ai/selection')).json()).keys).toEqual([key('photo', 1)]);
    s.device.longPress();
    await eventually(() => s.jobs.list().jobs.length === 3 && s.jobs.list().jobs[0].state === 'done', 8000);
    job = newest(s);
    expect(job).toMatchObject({ selectionSource: 'manual', requestedKeys: [key('photo', 1)] });
    expect(job.media.map((m) => m.key)).toEqual([key('photo', 1)]);
    expect((await (await s.fetch('/ai/selection')).json())).toMatchObject({ keys: [], max: 16 });

    // 4. Back to the prompt rule.
    s.device.longPress();
    await eventually(() => s.jobs.list().jobs.length === 4 && s.jobs.list().jobs[0].state === 'done', 8000);
    expect(newest(s).selectionSource).toBe('profile');

    // Limits of the manual selection.
    const tooMany = Array.from({ length: 17 }, (_, i) => key('photo', i + 1));
    const r = await s.fetch('/ai/selection', { method: 'PUT', headers: { 'Content-Type': 'application/json', 'X-VisionX-Request': '1' }, body: JSON.stringify({ keys: tooMany }) });
    expect(r.status).toBe(400);
    const missing = await s.fetch('/ai/selection', { method: 'PUT', headers: { 'Content-Type': 'application/json', 'X-VisionX-Request': '1' }, body: JSON.stringify({ keys: [key('photo', 99)] }) });
    expect(missing.status).toBe(404);
  });

  it('Video Scene Summary: the video only, at most 8 valid frames in time order, labelled as sampled stills without audio', async () => {
    const s = await live({ mock: { photos: 1, videos: 1 } });
    await s.post('/ai/prompts/active', { id: 'video-summary' });
    s.device.longPress();
    const job = await settled(s, 'done');
    expect(job).toMatchObject({ selectionSource: 'profile', mediaRule: { photos: 0, video: true, frames: 8 } });
    expect(job.media).toHaveLength(1);
    const video = job.media[0];
    expect(video).toMatchObject({ kind: 'video', totalFrames: 16 });
    const times = (video.frames ?? []).map((f) => f.timeMs);
    expect(times).toHaveLength(8);
    expect([...times].sort((a, b) => a - b)).toEqual(times);
    const req = /** @type {NonNullable<typeof s.gemini.generations[0]>} */ (s.gemini.generations.at(-1));
    expect(req.images).toHaveLength(8);
    expect(req.texts[0]).toMatch(/^Video VID_000001\.avi \(2\.0 s, no audio\): 8 still frames sampled in time order\. Frame 1 of 8, at 0\.0 s$/);
    expect(req.texts[7]).toMatch(/^Frame 8 of 8, at 1\.9 s$/);
    expect(req.body.systemInstruction.parts[0].text).toMatch(/sampled in time order .* never describe or guess audio/);
    expect(job.notes).toContain('Audio is not analyzed: the glasses record video without sound.');
  });

  it('skips damaged items: a website job takes the newest undamaged photo; a manual pick notes the skip; a damaged newest photo from the glasses is an error', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    const bytes = new Uint8Array(photo1.subarray(0, photo1.length >> 1)); // no JPEG end marker
    s.device.photos.push({ id: 2, name: 'IMG_000002.jpg', bytes });
    s.device.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 2, name: 'IMG_000002.jpg', sizeBytes: bytes.length, ...itemMeta({ bytes }, 'photo') } });
    await eventually(() => s.library.get(key('photo', 2))?.integrity === 'damaged', 8000);

    const web = await (await s.post('/ai/jobs', {})).json();
    expect(web).toMatchObject({ trigger: 'website', selectionSource: 'default' });
    let job = await settled(s, 'done');
    expect(job.media.map((m) => m.key)).toEqual([key('photo', 1)]);

    await s.fetch('/ai/selection', { method: 'PUT', headers: { 'Content-Type': 'application/json', 'X-VisionX-Request': '1' }, body: JSON.stringify({ keys: [key('photo', 2), key('photo', 1)] }) });
    await s.post('/ai/jobs', {});
    await eventually(() => s.jobs.list().jobs.length === 2 && s.jobs.list().jobs[0].state === 'done', 8000);
    job = newest(s);
    expect(job.selectionSource).toBe('manual');
    expect(job.media.map((m) => m.key)).toEqual([key('photo', 1)]);
    expect(job.skipped).toEqual([expect.objectContaining({ key: key('photo', 2), reason: expect.stringMatching(/damaged on the microSD card/) })]);

    const requestId = s.device.longPress({ photoId: 2 });
    await eventually(() => s.jobs.list().jobs.length === 3 && s.jobs.list().jobs[0].state === 'failed', 8000);
    expect(newest(s)).toMatchObject({ errorStage: 'media', errorCode: 'MediaDamaged' });
    await eventually(() => displays(s).some((d) => d.text === 'AI error: media damaged' && d.requestId === requestId));
    expect(s.gemini.generations).toHaveLength(2);
  });
});

describe('glasses requests', () => {
  it('a repeated ANALYZE_MEDIA is ignored; a new one while a job runs gets "Already analysing" with its requestId; Cancel stops the Gemini call', async () => {
    const s = await live();
    s.gemini.queue({ hang: true });
    const first = s.device.longPress();
    await eventually(() => s.gemini.hanging.size === 1, 8000);
    const job = newest(s);
    expect(job).toMatchObject({ state: 'running', trigger: 'glasses', requestId: first, dedupeKey: `${GLASSES}:${s.device.identity.bootId}:${first}` });

    // The same request again (a resent event): ignored, nothing shown.
    const before = displays(s).length;
    s.jobs.handleEvent({ event: 'ANALYZE_MEDIA', requestId: first, photoId: 3, videoId: 1 });
    // A new long press while it runs.
    const second = s.device.longPress();
    await eventually(() => displays(s).some((d) => d.text === ALREADY_ANALYSING));
    expect(displays(s).slice(before)).toEqual([expect.objectContaining({ text: ALREADY_ANALYSING, requestId: second })]);
    expect(s.jobs.list().jobs).toHaveLength(1);
    expect(s.device.state.analysing).toBe(first); // the first request's guard stays

    // Cancel during the provider call: the connection to Gemini is closed.
    const res = await s.post(`/ai/jobs/${job.id}/cancel`);
    expect(res.status).toBe(200);
    const done = await settled(s, 'cancelled');
    expect(done).toMatchObject({ errorStage: 'ai', errorCode: 'Cancelled', answer: null });
    await eventually(() => s.gemini.hanging.size === 0);
    await eventually(() => displays(s).some((d) => d.text === 'AI request cancelled' && d.requestId === first));
    expect(s.device.state.analysing).toBeNull(); // the guard is cleared by the matching requestId
  });

  it('Cancel during the media wait stops the wait; nothing is sent to Gemini', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    s.device.photos.push({ id: 2, name: 'IMG_000002.jpg', bytes: new Uint8Array(photo1) });
    s.device.state.interrupts.push({ afterBytes: 100, mode: 'stall', name: 'IMG_000002.jpg' });
    s.device.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 2, name: 'IMG_000002.jpg', sizeBytes: photo1.length, ...itemMeta({ bytes: photo1 }, 'photo') } });
    const requestId = s.device.longPress({ photoId: 2 });
    await eventually(() => s.jobs.list().jobs[0]?.state === 'waitingMedia', 8000);
    await new Promise((r) => setTimeout(r, 200));
    expect(newest(s).state).toBe('waitingMedia');
    await s.post(`/ai/jobs/${newest(s).id}/cancel`);
    const job = await settled(s, 'cancelled');
    expect(job).toMatchObject({ errorStage: 'media', errorCode: 'Cancelled' });
    expect(s.gemini.generations).toHaveLength(0);
    await eventually(() => displays(s).some((d) => d.text === 'AI request cancelled' && d.requestId === requestId));
  });

  it('timeouts: the media wait and the analysis are bounded by the settings', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    s.ai.settings.timeouts.mediaWaitS = 0.4;
    s.device.photos.push({ id: 2, name: 'IMG_000002.jpg', bytes: new Uint8Array(photo1) });
    s.device.state.interrupts.push({ afterBytes: 100, mode: 'stall', name: 'IMG_000002.jpg' });
    s.device.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 2, name: 'IMG_000002.jpg', sizeBytes: photo1.length, ...itemMeta({ bytes: photo1 }, 'photo') } });
    const r1 = s.device.longPress({ photoId: 2 });
    let job = await settled(s, 'failed');
    expect(job).toMatchObject({ errorStage: 'media', errorCode: 'Timeout' });
    await eventually(() => displays(s).some((d) => d.text === 'AI error: media not synced in time' && d.requestId === r1));
    expect(s.gemini.generations).toHaveLength(0);

    s.ai.settings.timeouts.analysisS = 0.4;
    s.gemini.queue({ hang: true });
    const r2 = s.device.longPress({ photoId: 1 });
    await eventually(() => s.jobs.list().jobs.length === 2 && s.jobs.list().jobs[0].state === 'failed', 8000);
    job = newest(s);
    expect(job).toMatchObject({ errorStage: 'ai', errorCode: 'AiTimeout' });
    expect(job.aiMs).toBeGreaterThanOrEqual(300);
    await eventually(() => displays(s).some((d) => d.text === 'AI error: no answer in time' && d.requestId === r2));
    await eventually(() => s.gemini.hanging.size === 0);
  });

  it('AI answers turned off: the long press gets a short note, nothing is sent to Gemini', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    await s.post('/gateway/background/settings', { autoAnswer: false }, s.auth);
    const requestId = s.device.longPress();
    const job = await settled(s, 'failed');
    expect(job).toMatchObject({ errorCode: 'AutoAnswerOff' });
    await eventually(() => displays(s).some((d) => d.text === 'AI answers are off on the computer' && d.requestId === requestId));
    expect(s.gemini.generations).toHaveLength(0);
  });
});

describe('failure journeys (fake Gemini)', () => {
  it('auth failure: "AI error: key rejected" with the requestId, the guard is cleared and the auth status says failed', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    s.gemini.validKeys.clear();
    const requestId = s.device.longPress();
    const job = await settled(s, 'failed');
    expect(job).toMatchObject({ errorStage: 'ai', errorCode: 'AiAuthFailed', errorMessage: expect.stringMatching(/rejected the API key/) });
    await eventually(() => displays(s).some((d) => d.text === 'AI error: key rejected' && d.requestId === requestId));
    expect(s.device.state.analysing).toBeNull();
    await eventually(() => s.ai.statuses().auth.state === 'failed');
    expect(s.ai.statuses().provider.state).toBe('ok');
    expect(s.gemini.generations).toHaveLength(1);
  });

  it('503 then success: one retry, the answer is delivered and the job notes it', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    s.gemini.queue({ status: 503, body: errorBody(503, 'UNAVAILABLE', 'The model is overloaded.') });
    s.device.longPress();
    const job = await settled(s, 'done');
    expect(job).toMatchObject({ attempts: 2, summarySource: 'model', delivery: { state: 'delivered' } });
    expect(job.notes).toContain('Google Gemini was busy; the request was sent a second time.');
    expect(s.gemini.generations).toHaveLength(2);
    expect(s.ai.statuses().provider.state).toBe('ok');
  });

  it('quota: no retry, "AI error: quota used up"', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    s.gemini.queue({ status: 429, body: { error: { code: 'quota_exceeded', message: 'Daily quota exceeded.' } }, headers: { 'Retry-After': '1' } });
    const requestId = s.device.longPress();
    const job = await settled(s, 'failed');
    expect(job).toMatchObject({ errorCode: 'AiQuotaExceeded' });
    expect(s.gemini.generations).toHaveLength(1);
    await eventually(() => displays(s).some((d) => d.text === 'AI error: quota used up' && d.requestId === requestId));
  });

  it('OLED delivery failure: deliveryFailed keeps the full answer; re-send shows it with the requestId', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    s.device.state.failDisplay = true;
    const requestId = s.device.longPress();
    let job = await settled(s, 'deliveryFailed');
    expect(job).toMatchObject({ errorStage: 'delivery', errorCode: 'DisplayFailed', delivery: { state: 'failed', attempts: 1 } });
    expect(job.answer).toBe(s.gemini.answer.split('\n\n').slice(1).join('\n\n'));
    expect(job.summary).toMatch(/^[^\n]{1,120}$/);
    s.device.state.failDisplay = false;
    const res = await s.post(`/ai/jobs/${job.id}/resend`);
    expect(res.status).toBe(200);
    job = await settled(s, 'done');
    expect(job).toMatchObject({ errorCode: null, delivery: { state: 'delivered', attempts: 2 } });
    const shown = displays(s).filter((d) => d.answerId === job.delivery.answerId);
    expect(shown[0]).toMatchObject({ requestId, firstPage: 0, page: 0 });
    expect(shown[0].text.split('\n')[0]).toBe('Summary');
    expect(s.device.state.analysing).toBeNull();
    // Re-send needs a finished job with an answer.
    expect((await s.post('/ai/jobs/nope/resend')).status).toBe(404);
  });

  it('no key: the job fails before any media or Gemini request, with a short OLED note', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 }, geminiKey: null });
    const requestId = s.device.longPress();
    const job = await settled(s, 'failed');
    expect(job).toMatchObject({ errorStage: 'preflight', errorCode: 'AiNotConfigured' });
    await eventually(() => displays(s).some((d) => d.text === 'AI error: no API key on the computer' && d.requestId === requestId));
    expect(s.gemini.requests).toHaveLength(0);
  });
});

describe('reliability: Gemini down, reboots and restarts', () => {
  it('Gemini down (503 on the request and its retry): failed AiUnavailable, a short OLED note, the provider status says unavailable', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    const down = { status: 503, body: errorBody(503, 'UNAVAILABLE', 'The service is currently unavailable.') };
    s.gemini.queue(down, down);
    const requestId = s.device.longPress();
    const job = await settled(s, 'failed');
    expect(job).toMatchObject({ errorStage: 'ai', errorCode: 'AiUnavailable' });
    expect(s.gemini.generations).toHaveLength(2);
    await eventually(() => displays(s).some((d) => d.text === 'AI error: service unavailable' && d.requestId === requestId));
    expect(s.device.state.analysing).toBeNull();
    await eventually(() => s.ai.statuses().provider.state === 'unavailable');
    expect(s.ai.statuses().provider.httpStatus).toBe(503);
    // Back up: the next long press works.
    s.device.longPress();
    await eventually(() => s.jobs.list().jobs.length === 2 && s.jobs.list().jobs[0].state === 'done', 8000);
  });

  it('a reboot during a job (new bootId): the answer is still shown; requestIds from 1 again are new requests, not duplicates', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    s.gemini.queue({ delayMs: 2500 });
    const first = s.device.longPress();
    await eventually(() => s.jobs.list().jobs[0]?.state === 'running', 6000);
    const bootBefore = s.device.identity.bootId;
    s.device.reboot();
    await eventually(() => s.session.state === 'live' && s.gateway.info?.bootId !== bootBefore, 6000);
    const job = await settled(s, 'done');
    expect(job).toMatchObject({ requestId: first, delivery: { state: 'delivered' } });
    expect(job.dedupeKey).toBe(`${GLASSES}:${bootBefore}:${first}`);
    expect(displays(s).at(-1)).toMatchObject({ answerId: job.delivery.answerId, requestId: first, firstPage: 0 });
    // The rebooted glasses count from 1 again: the same number is a new request.
    const again = s.device.longPress();
    expect(again).toBe(first);
    await eventually(() => s.jobs.list().jobs.length === 2 && s.jobs.list().jobs[0].state === 'done', 8000);
    expect(newest(s).dedupeKey).toBe(`${GLASSES}:${s.device.identity.bootId}:${again}`);
  });

  it('a Companion restart during a job: the job is marked interrupted (never re-run) and the next long press works', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    s.gemini.queue({ hang: true });
    s.device.longPress();
    await eventually(() => s.jobs.list().jobs[0]?.state === 'running', 6000);
    const id = s.jobs.list().jobs[0].id;
    await s.close({ keepDevice: true });
    stacks = stacks.filter((x) => x !== s);
    // No companion connected: the firmware clears its guard (PROTOCOL.md 9.2); the mock is told so.
    s.device.state.analysing = null;
    const again = await startStack({ device: s.device, stateDir: s.stateDir, library: { backoffMs: [50, 50, 50, 50, 50] } });
    stacks.push(again);
    expect(await again.restoreBackground()).toBe(true);
    await eventually(() => again.session.state === 'live');
    expect(again.jobs.get(id)).toMatchObject({ state: 'failed', errorCode: 'Interrupted' });
    again.device.longPress();
    await eventually(() => again.jobs.list().jobs.length === 2 && again.jobs.list().jobs[0].state === 'done', 8000);
    expect(again.gemini.generations).toHaveLength(1); // the interrupted job was not sent again
  });
});

describe('job list filters (AI History)', () => {
  it('filters by state, source and creation time, and keeps the cursor within the filter', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    s.device.longPress();
    await settled(s, 'done');
    const web = await (await s.post('/ai/jobs', { promptId: 'scene' })).json();
    await eventually(() => s.jobs.get(web.id)?.state === 'done', 8000);
    const list = async (/** @type {string} */ q) => (await (await s.fetch(`/ai/jobs?${q}`)).json()).jobs.map((/** @type {any} */ j) => j.trigger);
    expect(await list('trigger=glasses')).toEqual(['glasses']);
    expect(await list('trigger=website')).toEqual(['website']);
    expect(await list('trigger=website,glasses')).toEqual(['website', 'glasses']);
    expect(await list('state=failed')).toEqual([]);
    expect(await list('state=done&trigger=nonsense')).toEqual(['website', 'glasses']); // unknown values are ignored
    const first = /** @type {import('../server/ai/jobs.js').Job} */ (s.jobs.get(web.id));
    expect(await list(`from=${first.createdAt}`)).toEqual(['website']);
    expect(await list(`to=${first.createdAt - 1}`)).toEqual(['glasses']);
    const page = await (await s.fetch('/ai/jobs?state=done&limit=1')).json();
    expect(page.nextCursor).toBe(web.id);
    const next = await (await s.fetch(`/ai/jobs?state=done&limit=1&before=${page.nextCursor}`)).json();
    expect(next.jobs.map((/** @type {any} */ j) => j.trigger)).toEqual(['glasses']);
  });
});

describe('jobs.json', () => {
  it('records the prompt snapshot, media, model, timings, summary and delivery, and survives a restart', async () => {
    const s = await live({ mock: { photos: 1, videos: 0 } });
    const requestId = s.device.longPress();
    const job = await settled(s, 'done');
    expect(job).toMatchObject({
      trigger: 'glasses',
      requestId,
      provider: 'gemini',
      model: 'gemini-4-hydrogen',
      promptId: 'scene',
      promptText: expect.stringMatching(/\S/),
      selectionSource: 'default',
      media: [expect.objectContaining({ key: key('photo', 1), kind: 'photo' })],
      summarySource: 'model',
      delivery: { requested: true, state: 'delivered' },
    });
    expect(job.history.map((h) => h.state)).toEqual(['queued', 'waitingMedia', 'running', 'delivering', 'done']);
    expect(job.durationMs).toBeGreaterThanOrEqual(0);
    for (const t of ['createdAt', 'startedAt', 'mediaReadyAt', 'aiStartedAt', 'aiFinishedAt', 'finishedAt']) expect(job[/** @type {keyof typeof job} */ (t)]).toEqual(expect.any(Number));
    s.jobs.flush();
    const saved = JSON.parse(readFileSync(`${s.stateDir}/jobs.json`, 'utf8'));
    expect(saved.version).toBe(2);
    expect(saved.jobs[0]).toMatchObject({ id: job.id, answer: job.answer, summary: job.summary, state: 'done' });
    expect(JSON.stringify(saved)).not.toContain('fake-gemini-test-key');
  });
});
