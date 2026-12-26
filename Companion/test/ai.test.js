// @ts-check
// Google Gemini adapter, AI service and /ai routes. Every request goes to a
// FAKE Gemini API on 127.0.0.1 (scripts/fake-gemini.mjs) that answers in the
// documented formats: no request reaches Google and no real key is used.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { readFileSync } from 'node:fs';
import { afterEach, describe, expect, it } from 'vitest';
import { answerBody, errorBody, FAKE_KEY, startFakeGemini } from '../scripts/fake-gemini.mjs';
import { fileStore, keychainStore, memoryStore } from '../server/ai/credentials.js';
import { createGeminiProvider, MAX_REQUEST_BYTES, parseGenerateContent } from '../server/ai/gemini.js';
import { deriveSummary, parseReply, SUMMARY_MAX_CHARS } from '../server/ai/prompt.js';
import { AiService } from '../server/ai/service.js';
import { CSRF, eventually, startStack } from './helpers.js';

const jpeg = readFileSync(new URL('../mock/fixtures/photo-1.jpg', import.meta.url)).toString('base64');
const OTHER_KEY = 'removed-provider-placeholder-key-0000';

/** @type {Array<() => Promise<unknown> | unknown>} */
let cleanup = [];
afterEach(async () => {
  for (const c of cleanup.reverse()) await c();
  cleanup = [];
});

async function fake() {
  const g = await startFakeGemini();
  cleanup.push(() => g.close());
  return g;
}

/** @param {string} url */
function adapter(url) {
  /** @type {number[]} */
  const slept = [];
  const gemini = createGeminiProvider({ baseUrl: url, sleep: async (ms) => void slept.push(ms) });
  return { gemini, slept };
}

/** @param {ReturnType<typeof createGeminiProvider>} gemini @param {number} [timeoutMs] */
const ask = (gemini, timeoutMs = 5000, signal = /** @type {AbortSignal | undefined} */ (undefined)) =>
  gemini.analyze(FAKE_KEY, 'gemini-4-hydrogen', { images: [{ mediaType: 'image/jpeg', data: jpeg, label: 'Photo 1 of 1: IMG_000001.jpg' }], prompt: 'What is this?', system: 'SYSTEM', signal }, timeoutMs);

/** @param {Promise<unknown>} p */
async function failure(p) {
  try {
    await p;
  } catch (err) {
    return /** @type {import('../server/ai/errors.js').AiError} */ (err);
  }
  throw new Error('expected a failure');
}

function stateDir() {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vx-ai-'));
  cleanup.push(() => fs.rmSync(dir, { recursive: true, force: true }));
  return dir;
}

describe('Gemini adapter (fake Gemini API)', () => {
  it('sends the documented request: key in a header, inline images after their labels, LOW thinking, 8192 output tokens', async () => {
    const g = await fake();
    const { gemini } = adapter(g.url);
    const r = await ask(gemini);
    expect(r).toMatchObject({ text: expect.stringMatching(/^SUMMARY: /), model: 'gemini-4-hydrogen', finishReason: 'STOP', cutOff: false, attempts: 1 });
    const req = g.generations[0];
    expect(req.path).toBe('/v1beta/models/gemini-4-hydrogen:generateContent');
    expect(req.key).toBe(FAKE_KEY);
    expect(req.path).not.toContain(FAKE_KEY);
    expect(req.images).toEqual([{ mimeType: 'image/jpeg', bytes: Buffer.from(jpeg, 'base64').length }]);
    expect(req.texts).toEqual(['Photo 1 of 1: IMG_000001.jpg', 'What is this?']);
    expect(req.body.systemInstruction).toEqual({ parts: [{ text: 'SYSTEM' }] });
    expect(req.body.generationConfig).toEqual({ maxOutputTokens: 8192, thinkingConfig: { thinkingLevel: 'LOW' } });
  });

  it.each([
    [400, errorBody(400, 'INVALID_ARGUMENT', 'Bad.'), 'AiBadRequest'],
    [400, errorBody(400, 'INVALID_ARGUMENT', 'API key not valid.', [{ '@type': 'type.googleapis.com/google.rpc.ErrorInfo', reason: 'API_KEY_INVALID', domain: 'googleapis.com' }]), 'AiAuthFailed'],
    [400, errorBody(400, 'FAILED_PRECONDITION', 'Billing.'), 'AiBadRequest'],
    [401, errorBody(401, 'UNAUTHENTICATED', 'API key expired.'), 'AiAuthFailed'],
    [402, { error: { code: 'payment_required', message: 'Prepay credit depleted.' } }, 'AiQuotaExceeded'],
    [403, errorBody(403, 'PERMISSION_DENIED', `Key ${FAKE_KEY} was reported as leaked.`), 'AiPermissionDenied'],
    [404, errorBody(404, 'NOT_FOUND', 'models/x is not found.'), 'AiModelNotFound'],
    [429, errorBody(429, 'RESOURCE_EXHAUSTED', 'Slow down.'), 'AiRateLimited'],
    [429, { error: { code: 'quota_exceeded', message: 'Daily quota.' } }, 'AiQuotaExceeded'],
    [429, errorBody(429, 'RESOURCE_EXHAUSTED', 'Quota.', [{ '@type': 'type.googleapis.com/google.rpc.QuotaFailure', violations: [{ quotaId: 'GenerateRequestsPerDayPerProjectPerModel-FreeTier', quotaMetric: 'generativelanguage.googleapis.com/generate_content_free_tier_requests' }] }]), 'AiQuotaExceeded'],
    [429, errorBody(429, 'RESOURCE_EXHAUSTED', 'Per minute.', [{ '@type': 'type.googleapis.com/google.rpc.QuotaFailure', violations: [{ quotaId: 'GenerateRequestsPerMinutePerProjectPerModel' }] }]), 'AiRateLimited'],
    [500, errorBody(500, 'INTERNAL', 'Oops.'), 'AiServerError'],
    [503, errorBody(503, 'UNAVAILABLE', 'Overloaded.'), 'AiUnavailable'],
    [504, errorBody(504, 'DEADLINE_EXCEEDED', 'Deadline.'), 'AiProviderTimeout'],
  ])('maps HTTP %i (%j) to %s without quoting Google or the key', async (status, body, code) => {
    const g = await fake();
    const { gemini } = adapter(g.url);
    g.queue({ status, body }, { status, body }); // a retried 503/504 fails again
    const err = await failure(ask(gemini));
    expect(err.code).toBe(code);
    expect(err.httpStatus).toBe(status);
    expect(err.message).not.toContain(FAKE_KEY);
    expect(err.message).not.toMatch(/Slow down|Oops|leaked|Overloaded/);
    // Only 503/504 are retried (once).
    expect(g.generations).toHaveLength(status === 503 || status === 504 ? 2 : 1);
  });

  it('retries once, only for 503/504 and a short Retry-After', async () => {
    const g = await fake();
    const { gemini, slept } = adapter(g.url);
    g.queue({ status: 503, body: errorBody(503, 'UNAVAILABLE', 'x') });
    expect(await ask(gemini)).toMatchObject({ attempts: 2 });
    g.queue({ status: 504, body: errorBody(504, 'DEADLINE_EXCEEDED', 'x') });
    expect(await ask(gemini)).toMatchObject({ attempts: 2 });
    g.queue({ status: 429, body: errorBody(429, 'RESOURCE_EXHAUSTED', 'x'), headers: { 'Retry-After': '3' } });
    expect(await ask(gemini)).toMatchObject({ attempts: 2 });
    g.queue({ status: 429, body: errorBody(429, 'RESOURCE_EXHAUSTED', 'x', [{ '@type': 'type.googleapis.com/google.rpc.RetryInfo', retryDelay: '2s' }]) });
    expect(await ask(gemini)).toMatchObject({ attempts: 2 });
    expect(slept).toEqual([1000, 1000, 3000, 2000]);
    expect(g.generations).toHaveLength(8);

    // Not retried: a long Retry-After, a quota, auth, permission, invalid requests.
    for (const r of [
      { status: 429, body: errorBody(429, 'RESOURCE_EXHAUSTED', 'x'), headers: { 'Retry-After': '30' } },
      { status: 429, body: { error: { code: 'quota_exceeded', message: 'x' } }, headers: { 'Retry-After': '1' } },
      { status: 401, body: errorBody(401, 'UNAUTHENTICATED', 'x') },
      { status: 403, body: errorBody(403, 'PERMISSION_DENIED', 'x') },
      { status: 400, body: errorBody(400, 'INVALID_ARGUMENT', 'x') },
    ]) {
      const before = g.generations.length;
      g.queue(r);
      const err = await failure(ask(gemini));
      expect(g.generations.length - before).toBe(1);
      if (r.status === 429 && r.headers?.['Retry-After'] === '30') expect(err).toMatchObject({ code: 'AiRateLimited', retryAfterS: 30 });
    }
    expect(slept).toHaveLength(4);
  });

  it('does not retry past the deadline', async () => {
    const g = await fake();
    const { gemini, slept } = adapter(g.url);
    g.queue({ status: 429, body: errorBody(429, 'RESOURCE_EXHAUSTED', 'x'), headers: { 'Retry-After': '9' } });
    const err = await failure(ask(gemini, 3000));
    expect(err.code).toBe('AiRateLimited');
    expect(slept).toEqual([]);
    expect(g.generations).toHaveLength(1);
  });

  it('caps the whole request at 18 MB, before anything is sent', async () => {
    const g = await fake();
    const { gemini } = adapter(g.url);
    const big = Buffer.alloc(7 * 1024 * 1024, 1).toString('base64'); // ~9.3 MB as base64
    const err = await failure(
      gemini.analyze(FAKE_KEY, 'gemini-4-hydrogen', { images: [{ mediaType: 'image/jpeg', data: big }, { mediaType: 'image/jpeg', data: big }], prompt: 'x', system: 's' }, 5000),
    );
    expect(err.code).toBe('AiTooLarge');
    expect(err.message).toMatch(/at most 18 MB/);
    expect(MAX_REQUEST_BYTES).toBe(18 * 1024 * 1024);
    expect(g.requests).toHaveLength(0);
  });

  it('reports a cut-off answer and safety or recitation blocks as distinct outcomes', () => {
    expect(parseGenerateContent(answerBody('Partial text', { finishReason: 'MAX_TOKENS' }), 'm')).toMatchObject({ text: 'Partial text', cutOff: true, finishReason: 'MAX_TOKENS' });
    expect(() => parseGenerateContent(answerBody('', { finishReason: 'MAX_TOKENS' }), 'm')).toThrow(expect.objectContaining({ code: 'AiCutOff' }));
    expect(() => parseGenerateContent(answerBody('x', { finishReason: 'SAFETY' }), 'm')).toThrow(expect.objectContaining({ code: 'AiBlocked', category: 'SAFETY', message: expect.stringMatching(/safety/) }));
    expect(() => parseGenerateContent(answerBody('x', { finishReason: 'RECITATION' }), 'm')).toThrow(expect.objectContaining({ code: 'AiBlocked', category: 'RECITATION', message: expect.stringMatching(/recite/) }));
    expect(() => parseGenerateContent({ promptFeedback: { blockReason: 'PROHIBITED_CONTENT' } }, 'm')).toThrow(expect.objectContaining({ code: 'AiBlocked', category: 'PROHIBITED_CONTENT' }));
    expect(() => parseGenerateContent(answerBody(''), 'm')).toThrow(expect.objectContaining({ code: 'AiEmpty' }));
    // Thought parts are never part of the answer.
    const withThoughts = { candidates: [{ content: { parts: [{ text: 'thinking...', thought: true }, { text: 'Answer.' }] }, finishReason: 'STOP' }], modelVersion: 'gemini-4-hydrogen-001' };
    expect(parseGenerateContent(withThoughts, 'm')).toMatchObject({ text: 'Answer.', model: 'gemini-4-hydrogen-001' });
  });

  it('cancels with the AbortSignal and stops at its own deadline', async () => {
    const g = await fake();
    const { gemini } = adapter(g.url);
    g.queue({ hang: true });
    const controller = new AbortController();
    const pending = failure(ask(gemini, 10_000, controller.signal));
    await eventually(() => g.hanging.size === 1);
    controller.abort();
    expect((await pending).code).toBe('AiCancelled');
    await eventually(() => g.hanging.size === 0); // the connection was closed
    g.queue({ hang: true });
    const started = Date.now();
    expect((await failure(ask(gemini, 300))).code).toBe('AiTimeout');
    expect(Date.now() - started).toBeLessThan(3000);
  });

  it('key check: GET models/{model} with the key in a header; any HTTP answer is "internet reachable"', async () => {
    const g = await fake();
    const { gemini } = adapter(g.url);
    await gemini.test(FAKE_KEY, 'gemini-4-neon');
    expect(g.requests.at(-1)).toMatchObject({ method: 'GET', path: '/v1beta/models/gemini-4-neon', key: FAKE_KEY });
    expect((await failure(gemini.test('wrong-key-wrong-key-123', 'gemini-4-neon'))).code).toBe('AiAuthFailed');
    expect((await failure(gemini.test(FAKE_KEY, 'gemini-0'))).code).toBe('AiModelNotFound');
    expect(await gemini.checkInternet()).toBe(404);
    expect(g.requests.at(-1)).toMatchObject({ method: 'HEAD', key: null });
  });
});

describe('summary', () => {
  it('uses a valid SUMMARY line and keeps the full answer without it', () => {
    expect(parseReply('SUMMARY: A red bicycle.\n\nA red bicycle leans on a wall.\nSecond paragraph.')).toEqual({
      summary: 'A red bicycle.',
      summarySource: 'model',
      answer: 'A red bicycle leans on a wall.\nSecond paragraph.',
    });
    expect(parseReply('**Summary:** Two people talk.\n\nThey stand by a door.')).toMatchObject({ summary: 'Two people talk.', summarySource: 'model', answer: 'They stand by a door.' });
    expect(parseReply('SUMMARY: Only this.')).toEqual({ summary: 'Only this.', summarySource: 'model', answer: 'Only this.' });
  });

  it('missing: derived from the first sentence', () => {
    expect(parseReply('A dog sits. It is brown.')).toEqual({ summary: 'A dog sits.', summarySource: 'derived', answer: 'A dog sits. It is brown.' });
    expect(parseReply('')).toEqual({ summary: '', summarySource: 'derived', answer: '' });
  });

  it('too long: derived and cut at a word boundary (120 characters at most); the answer stays whole', () => {
    const long = `SUMMARY: ${'word '.repeat(40)}end.\n\n${'The answer goes on. '.repeat(30)}`;
    const r = parseReply(long);
    expect(r.summarySource).toBe('derived');
    expect(r.answer).toBe('The answer goes on. '.repeat(30).trim());
    expect(r.summary).toBe('The answer goes on.');
    const s = deriveSummary(`${'abcdefghij '.repeat(20)}.`);
    expect(Array.from(s).length).toBeLessThanOrEqual(SUMMARY_MAX_CHARS);
    expect(s).toMatch(/^(abcdefghij )+abcdefghij\.\.\.$/);
    expect(deriveSummary('x'.repeat(300))).toBe(`${'x'.repeat(117)}...`); // one long word
  });

  it('Unicode: characters (not bytes) are counted; nothing is split inside a character', () => {
    const emoji = '🚲'.repeat(110); // 110 characters, 440 bytes
    expect(parseReply(`SUMMARY: ${emoji}\n\nA bike.`)).toMatchObject({ summary: emoji, summarySource: 'model' });
    const accented = `Le vélo rouge est appuyé contre un mur de briques près de la gare, à côté d'un banc en bois et d'une poubelle verte ${'très '.repeat(10)}.`;
    const s = deriveSummary(accented);
    expect(Array.from(s).length).toBeLessThanOrEqual(SUMMARY_MAX_CHARS);
    expect(s.endsWith('...')).toBe(true);
    expect(s).not.toMatch(/�/);
    expect(deriveSummary('🚲'.repeat(200))).toBe(`${'🚲'.repeat(117)}...`);
  });
});

describe('AI service', () => {
  it('migrates a removed provider to Gemini with a visible notice and keeps the other key untouched', async () => {
    const dir = stateDir();
    fs.writeFileSync(path.join(dir, 'ai-settings.json'), JSON.stringify({ provider: 'openai', models: { gemini: 'gemini-3.8-flash', openai: 'gpt-6.1-terra', anthropic: 'claude-opus-5-5' } }));
    const credentials = memoryStore();
    await credentials.set(/** @type {any} */ ('openai'), OTHER_KEY);
    const g = await fake();
    const ai = new AiService({ stateDir: dir, credentials, baseUrl: g.url, statusIntervalMs: 0 });
    expect(ai.selection()).toEqual({ provider: 'gemini', model: 'gemini-3.8-flash' });
    const status = await ai.status();
    expect(status.notices).toEqual([expect.stringMatching(/^OpenAI is no longer supported: the AI provider is now Google Gemini \(gemini-3\.8-flash\)/)]);
    expect(status.providers.map((p) => p.id)).toEqual(['gemini']);
    expect(status.configured).toBe(false);
    await eventually(() => JSON.parse(fs.readFileSync(path.join(dir, 'ai-settings.json'), 'utf8')).version === 2);
    const saved = JSON.parse(fs.readFileSync(path.join(dir, 'ai-settings.json'), 'utf8'));
    expect(saved).toMatchObject({ version: 2, provider: 'gemini', model: 'gemini-3.8-flash', media: { photos: 3, video: true, frames: 8 }, timeouts: { analysisS: 90, mediaWaitS: 90 } });
    expect(saved.notices).toHaveLength(1);
    expect(await credentials.get(/** @type {any} */ ('openai'))).toBe(OTHER_KEY); // never deleted
    // The notice stays until dismissed, also after a restart.
    expect((await new AiService({ stateDir: dir, credentials, baseUrl: g.url, statusIntervalMs: 0 }).status()).notices).toHaveLength(1);
    ai.dismissNotices();
    expect((await new AiService({ stateDir: dir, credentials, baseUrl: g.url, statusIntervalMs: 0 }).status()).notices).toEqual([]);

    const claude = stateDir();
    fs.writeFileSync(path.join(claude, 'ai-settings.json'), JSON.stringify({ provider: 'anthropic', models: { anthropic: 'claude-opus-5-5' } }));
    const c = new AiService({ stateDir: claude, credentials: memoryStore(), baseUrl: g.url, statusIntervalMs: 0 });
    expect(c.selection().model).toBe('gemini-4-hydrogen');
    expect((await c.status()).notices[0]).toMatch(/^Anthropic Claude is no longer supported/);
    const env = new AiService({ stateDir: stateDir(), credentials: memoryStore(), baseUrl: g.url, statusIntervalMs: 0, legacyEnvKey: true });
    expect((await env.status()).notices[0]).toMatch(/ANTHROPIC_API_KEY in \.env is no longer used/);
    const retired = stateDir();
    fs.writeFileSync(path.join(retired, 'ai-settings.json'), JSON.stringify({ version: 2, provider: 'gemini', model: 'gemini-4-argon' }));
    const r = new AiService({ stateDir: retired, credentials: memoryStore(), baseUrl: g.url, statusIntervalMs: 0 });
    expect(r.model).toBe('gemini-4-carbon');
    expect((await r.status()).notices[0]).toMatch(/gemini-4-argon is no longer offered/);
  });

  it('validates settings: model, media defaults (photos 0-6, frames 1-12) and timeouts (30-180 s, 10-300 s)', async () => {
    const g = await fake();
    const ai = new AiService({ stateDir: stateDir(), credentials: memoryStore(), baseUrl: g.url, statusIntervalMs: 0 });
    expect(() => ai.setSettings({ provider: 'openai' })).toThrow(/Only Google Gemini/);
    expect(() => ai.setSettings({ model: 'gpt-6.1-terra' })).toThrow(/not a Gemini model/);
    expect(() => ai.setSettings({ media: { photos: 7, video: true, frames: 8 } })).toThrow(/0-6/);
    expect(() => ai.setSettings({ media: { photos: 1, video: true, frames: 13 } })).toThrow(/1-12/);
    expect(() => ai.setSettings({ media: { photos: 0, video: false, frames: 8 } })).toThrow(/at least one/);
    expect(() => ai.setSettings({ timeouts: { analysisS: 29 } })).toThrow(/30-180/);
    expect(() => ai.setSettings({ timeouts: { mediaWaitS: 301 } })).toThrow(/10-300/);
    ai.setSettings({ model: 'gemini-4-neon', media: { photos: 0, video: true, frames: 12 }, timeouts: { analysisS: 180, mediaWaitS: 10 } });
    expect(ai.media).toEqual({ photos: 0, video: true, frames: 12 });
    expect(ai.analysisTimeoutMs).toBe(180_000);
    expect(ai.mediaWaitMs).toBe(10_000);
  });

  it('keeps the statuses apart and persists them; a gateway problem is never a provider failure', async () => {
    const dir = stateDir();
    const g = await fake();
    const credentials = memoryStore();
    const ai = new AiService({ stateDir: dir, credentials, baseUrl: g.url, statusIntervalMs: 0 });
    // No key: auth says so; the provider was not asked; the internet is checked keyless.
    await ai.refreshStatuses();
    expect(ai.statuses()).toMatchObject({ internet: { state: 'ok', httpStatus: 404 }, provider: { state: 'unknown' }, auth: { state: 'noKey' } });
    await expect(ai.analyze({ model: 'gemini-4-hydrogen', images: [], prompt: 'x', system: 's' })).rejects.toMatchObject({ code: 'AiNotConfigured' });
    expect(ai.statuses().provider.state).toBe('unknown');
    expect(g.requests.filter((r) => r.key !== null)).toHaveLength(0);

    // A rejected key: auth failed, but Gemini and the internet are fine.
    await credentials.set('gemini', 'rejected-key-0000000000');
    await ai.checkAuth();
    expect(ai.statuses()).toMatchObject({ internet: { state: 'ok' }, provider: { state: 'ok', httpStatus: 401 }, auth: { state: 'failed', code: 'AiAuthFailed' } });
    await credentials.set('gemini', FAKE_KEY);
    await ai.checkAuth();
    expect(ai.statuses().auth).toMatchObject({ state: 'ok', model: 'gemini-4-hydrogen' });

    // Gemini overloaded: the provider is unavailable; the key is still fine.
    g.queue({ status: 503, body: errorBody(503, 'UNAVAILABLE', 'x') }, { status: 503, body: errorBody(503, 'UNAVAILABLE', 'x') });
    await expect(ai.analyze({ model: 'gemini-4-hydrogen', images: [], prompt: 'x', system: 's', timeoutMs: 5000 })).rejects.toMatchObject({ code: 'AiUnavailable' });
    expect(ai.statuses()).toMatchObject({ provider: { state: 'unavailable', httpStatus: 503 }, auth: { state: 'ok' }, internet: { state: 'ok' } });

    // An auth error during an analysis re-checks the key.
    g.validKeys.clear();
    await expect(ai.analyze({ model: 'gemini-4-hydrogen', images: [], prompt: 'x', system: 's' })).rejects.toMatchObject({ code: 'AiAuthFailed' });
    await eventually(() => ai.statuses().auth.state === 'failed');

    // Persisted: a restart shows the last known statuses.
    const again = new AiService({ stateDir: dir, credentials, baseUrl: g.url, statusIntervalMs: 0 });
    expect(again.statuses()).toMatchObject({ internet: { state: 'ok' }, provider: { state: 'ok', httpStatus: 401 }, auth: { state: 'failed' } });

    // The internet down: the HEAD fails; the auth check cannot reach Gemini.
    await g.close();
    cleanup = cleanup.filter((c) => c !== cleanup[0]);
    await again.refreshStatuses();
    expect(again.statuses()).toMatchObject({ internet: { state: 'down' }, provider: { state: 'unreachable' }, auth: { state: 'error', code: 'AiUnreachable' } });
  });
});

describe('/ai routes', () => {
  /** @type {Array<Awaited<ReturnType<typeof startStack>>>} */
  const stacks = [];
  afterEach(async () => {
    for (const s of stacks.splice(0)) await s.close().catch(() => {});
  });
  /** @param {Parameters<typeof startStack>[0]} [o] */
  const stack = async (o) => {
    const s = await startStack(o);
    stacks.push(s);
    return s;
  };

  it('saves the key without ever returning it, tests it, and removes it; only Gemini', async () => {
    const s = await stack({ geminiKey: null });
    const before = await (await s.fetch('/ai/status')).json();
    expect(before).toMatchObject({ provider: 'gemini', providerLabel: 'Google Gemini', configured: false, model: 'gemini-4-hydrogen', media: { photos: 3, video: true, frames: 8 } });
    expect(before.providers).toHaveLength(1);
    expect((await s.post('/ai/test', {})).status).toBe(503);
    expect((await s.post('/ai/keys/openai', { apiKey: OTHER_KEY })).status).toBe(400);
    const saved = await s.post('/ai/keys/gemini', { apiKey: FAKE_KEY });
    expect(saved.status).toBe(200);
    const body = await saved.text();
    expect(body).not.toContain(FAKE_KEY);
    expect(JSON.parse(body)).toMatchObject({ configured: true, providers: [{ keySource: 'memory' }] });
    const tested = await s.post('/ai/test', { model: 'gemini-4-neon' });
    expect(await tested.json()).toEqual({ ok: true, provider: 'gemini', model: 'gemini-4-neon' });
    expect(s.logs.join('\n')).not.toContain(FAKE_KEY);
    expect((await (await s.fetch('/ai/keys/gemini', { method: 'DELETE', headers: CSRF })).json()).configured).toBe(false);
    expect((await s.post('/ai/settings', { provider: 'anthropic' })).status).toBe(400);
    expect((await (await s.post('/ai/settings', { model: 'gemini-3.6-flash', media: { photos: 2, video: false, frames: 4 }, timeouts: { analysisS: 60 } })).json())).toMatchObject({
      model: 'gemini-3.6-flash',
      media: { photos: 2, video: false, frames: 4 },
      timeouts: { analysisS: 60, mediaWaitS: 90 },
    });
  });

  it('upload-and-analyze and the legacy prompt setting are gone', async () => {
    const s = await stack();
    expect((await s.post('/ai/analyze', { prompt: 'x' })).status).toBe(404);
    await s.connect();
    const r = await s.post('/gateway/background/settings', { prompt: 'Read the sign.' }, s.auth);
    expect(r.status).toBe(400);
    expect((await r.json()).error.message).toMatch(/Prompt Studio/);
    const ok = await (await s.post('/gateway/background/settings', { autoAnswer: false, displayMs: 10000 }, s.auth)).json();
    expect(ok.settings).toEqual({ autoAnswer: false, displayMs: 10000, activePromptId: 'scene', activePromptName: 'General Scene Description' });
  });

  it('guards: /ai/test, keys and settings are this computer only; the rest needs the pairing code from the LAN', async () => {
    const s = await stack({ peerAddress: (req) => (req.headers['x-test-peer'] === 'lan' ? '192.168.1.50' : req.socket.remoteAddress) });
    await s.connect();
    expect((await s.post('/gateway/background', { enabled: true }, s.auth)).status).toBe(200);
    await eventually(() => s.session.state === 'live');
    const lan = { 'x-test-peer': 'lan' };
    const phone = (/** @type {string} */ p, /** @type {RequestInit} */ init = {}) => s.fetch(p, { ...init, headers: { ...lan, ...CSRF, 'Content-Type': 'application/json', ...(init.headers ?? {}) } });
    for (const p of ['/ai/status', '/ai/prompts', '/ai/jobs', '/ai/selection']) {
      expect((await phone(p)).status).toBe(401);
      expect((await phone(p, { headers: s.auth })).status).toBe(200);
    }
    expect((await phone('/ai/statuses/refresh', { method: 'POST' })).status).toBe(401);
    for (const [p, method] of [['/ai/test', 'POST'], ['/ai/settings', 'POST'], ['/ai/keys/gemini', 'POST'], ['/ai/keys/gemini', 'DELETE']]) {
      const r = await phone(p, { method, headers: s.auth, body: method === 'POST' ? JSON.stringify({ apiKey: FAKE_KEY }) : undefined });
      expect(r.status).toBe(403);
      expect((await r.json()).error.code).toBe('LocalOnly');
    }
    expect(s.gemini.requests.filter((r) => r.method === 'GET')).toHaveLength(0); // the refused test sent nothing
  });

  it('runs the startup checks and reports the statuses in the overview', async () => {
    const s = await stack({ ai: { startChecks: true } });
    await eventually(() => s.ai.statuses().auth.state === 'ok' && s.ai.statuses().internet.state === 'ok');
    const ov = await (await s.fetch('/gateway/overview')).json();
    expect(ov.ai.statuses).toMatchObject({ internet: { state: 'ok' }, auth: { state: 'ok', model: 'gemini-4-hydrogen' }, provider: { state: 'ok' }, job: null });
    expect(ov.ai.test).toMatchObject({ ok: true, model: 'gemini-4-hydrogen' });
    const refreshed = await (await s.post('/ai/statuses/refresh')).json();
    expect(refreshed.internet.state).toBe('ok');
  });
});

describe('key stores', () => {
  it('file store: 0600 file in a 0700 folder, removed when the last key goes', async () => {
    const dir = fs.mkdtempSync(`${fs.realpathSync(process.env.TMPDIR ?? '/tmp')}/vx-keys-`);
    cleanup.push(async () => fs.rmSync(dir, { recursive: true, force: true }));
    const store = fileStore(`${dir}/state`);
    await store.set('gemini', FAKE_KEY);
    expect(fs.statSync(store.location).mode & 0o777).toBe(0o600);
    expect(fs.statSync(`${dir}/state`).mode & 0o777).toBe(0o700);
    expect(await store.get('gemini')).toBe(FAKE_KEY);
    expect(await store.get('visionx-pairing')).toBeNull();
    await store.clear('gemini');
    expect(fs.existsSync(store.location)).toBe(false);
  });

  it('Keychain store: the key goes to `security` on stdin, never in its arguments', async () => {
    /** @type {Array<{ args: string[], stdin?: string }>} */
    const runs = [];
    /** @type {Map<string, string>} */
    const items = new Map();
    const store = keychainStore({
      run: async (args, stdin) => {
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
      },
    });
    expect(await store.get('gemini')).toBeNull();
    await store.set('gemini', FAKE_KEY);
    expect(await store.get('gemini')).toBe(FAKE_KEY);
    for (const r of runs) expect(r.args.join(' ')).not.toContain(FAKE_KEY);
    expect(runs.some((r) => r.stdin?.includes(FAKE_KEY))).toBe(true);
    await store.clear('gemini');
    expect(await store.get('gemini')).toBeNull();
    await expect(store.set('gemini', 'bad key"; rm -rf ~')).rejects.toThrow();
  });
});

describe('test guards (test/setup.js)', () => {
  it('refuses the real macOS Keychain and any host outside this computer and the LAN', async () => {
    await expect(keychainStore().get('gemini')).rejects.toThrow(/test guard/);
    await expect(fetch('https://generativelanguage.googleapis.com/')).rejects.toThrow(/test guard/);
  });
});
