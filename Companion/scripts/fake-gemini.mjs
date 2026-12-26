// @ts-check
// A FAKE Google Gemini API on 127.0.0.1 for tests and the e2e run: no request
// ever reaches Google. It answers the REST calls the Companion makes
// (server/ai/gemini.js):
//
//   HEAD /                                         internet check (any answer = reachable)
//   GET  /v1beta/models/{model}                    key and model check
//   POST /v1beta/models/{model}:generateContent    analysis
//
// in the documented formats (errors: {error: {code, message, status,
// details}}). Tests script responses with `queue()`; without a scripted
// response a valid key gets `answer`. Every request is recorded (image data
// is summarised, never kept).
//
// Standalone: node scripts/fake-gemini.mjs [port]

import http from 'node:http';
import { fileURLToPath } from 'node:url';

export const FAKE_KEY = 'fake-gemini-test-key-000000000000';
export const FAKE_SUMMARY = 'A red bicycle against a brick wall.';
export const FAKE_ANSWER = 'A red bicycle leans against a brick wall. Nothing else is in view.';

/**
 * @typedef {{ status?: number, body?: unknown, headers?: Record<string, string>, delayMs?: number, hang?: boolean }} Scripted
 * @typedef {{ method: string, path: string, model: string | null, key: string | null, at: number, bytes: number,
 *   body: any, images: Array<{ mimeType: string, bytes: number }>, texts: string[] }} Recorded
 */

/** A documented error body. @param {number} code @param {string} status @param {string} message @param {unknown[]} [details] */
export function errorBody(code, status, message, details) {
  return { error: { code, message, status, ...(details ? { details } : {}) } };
}

/** A generateContent answer. @param {string} text @param {{ finishReason?: string, model?: string }} [o] */
export function answerBody(text, o = {}) {
  return {
    candidates: [{ content: { role: 'model', parts: text ? [{ text }] : [] }, finishReason: o.finishReason ?? 'STOP', index: 0 }],
    modelVersion: o.model ?? undefined,
    usageMetadata: { promptTokenCount: 10, candidatesTokenCount: 10, totalTokenCount: 20 },
  };
}

/** @param {{ port?: number, models?: string[], validKeys?: string[] }} [options] */
export async function startFakeGemini(options = {}) {
  /** @type {Recorded[]} */
  const requests = [];
  /** @type {Scripted[]} */
  const scripted = [];
  const fake = {
    url: '',
    port: 0,
    requests,
    /** Model ids the fake offers. */
    models: new Set(options.models ?? ['gemini-4-carbon', 'gemini-4-neon', 'gemini-4-hydrogen', 'gemini-3.8-flash', 'gemini-3.6-flash', 'gemini-3.5-flash-lite']),
    /** Keys accepted; others get 401 UNAUTHENTICATED (the documented "authentication" error). */
    validKeys: new Set(options.validKeys ?? [FAKE_KEY]),
    /** The default answer text (with the SUMMARY line the Companion asks for). */
    answer: `SUMMARY: ${FAKE_SUMMARY}\n\n${FAKE_ANSWER}`,
    /** Scripts the next generateContent responses, in order. @param {...Scripted} r */
    queue(...r) {
      scripted.push(...r);
    },
    /** generateContent requests only. */
    get generations() {
      return requests.filter((r) => r.method === 'POST');
    },
    /** @type {Set<http.ServerResponse>} */
    hanging: new Set(),
    close() {
      for (const res of fake.hanging) res.destroy();
      server.closeAllConnections();
      return new Promise((resolve) => server.close(() => resolve(undefined)));
    },
  };

  const server = http.createServer((req, res) => {
    const chunks = /** @type {Buffer[]} */ ([]);
    req.on('data', (c) => chunks.push(c));
    req.on('end', () => void handle(req, res, Buffer.concat(chunks)));
  });

  /** @param {http.ServerResponse} res @param {number} status @param {unknown} body @param {Record<string, string>} [headers] */
  const send = (res, status, body, headers = {}) => {
    res.writeHead(status, { 'Content-Type': 'application/json; charset=UTF-8', ...headers });
    res.end(body === undefined ? '' : JSON.stringify(body));
  };

  /** @param {http.IncomingMessage} req @param {http.ServerResponse} res @param {Buffer} raw */
  async function handle(req, res, raw) {
    const url = new URL(req.url ?? '/', 'http://fake');
    const m = /^\/v1beta\/models\/([^/:]+)(:generateContent)?$/.exec(url.pathname);
    const key = typeof req.headers['x-goog-api-key'] === 'string' ? req.headers['x-goog-api-key'] : null;
    /** @type {any} */
    let body = null;
    try {
      body = raw.length ? JSON.parse(raw.toString('utf8')) : null;
    } catch {
      body = null;
    }
    /** @type {Recorded} */
    const rec = { method: req.method ?? '', path: url.pathname, model: m ? decodeURIComponent(m[1]) : null, key, at: Date.now(), bytes: raw.length, body: null, images: [], texts: [] };
    if (body?.contents) {
      for (const part of body.contents.flatMap((/** @type {any} */ c) => c.parts ?? [])) {
        const blob = part.inlineData ?? part.inline_data;
        if (blob) rec.images.push({ mimeType: blob.mimeType ?? blob.mime_type, bytes: Buffer.byteLength(String(blob.data ?? ''), 'base64') });
        else if (typeof part.text === 'string') rec.texts.push(part.text);
      }
      rec.body = { systemInstruction: body.systemInstruction, generationConfig: body.generationConfig };
    }
    requests.push(rec);

    if (req.method === 'HEAD') return void (res.writeHead(404), res.end());
    if (!m) return send(res, 404, errorBody(404, 'NOT_FOUND', 'Not found.'));
    if (!key || !fake.validKeys.has(key)) return send(res, 401, errorBody(401, 'UNAUTHENTICATED', 'API key not valid. Please pass a valid API key.'));
    const model = decodeURIComponent(m[1]);
    if (!fake.models.has(model)) return send(res, 404, errorBody(404, 'NOT_FOUND', `models/${model} is not found for API version v1beta.`));
    if (req.method === 'GET' && !m[2]) {
      return send(res, 200, { name: `models/${model}`, displayName: model, supportedGenerationMethods: ['generateContent', 'countTokens'] });
    }
    if (req.method !== 'POST' || !m[2]) return send(res, 405, errorBody(405, 'METHOD_NOT_ALLOWED', 'Method not allowed.'));
    const next = scripted.shift();
    if (next?.hang) {
      fake.hanging.add(res);
      res.on('close', () => fake.hanging.delete(res));
      return;
    }
    if (next?.delayMs) await new Promise((r) => setTimeout(r, next.delayMs));
    if (res.destroyed) return;
    if (next) return send(res, next.status ?? 200, next.body ?? answerBody(fake.answer, { model }), next.headers);
    send(res, 200, answerBody(fake.answer, { model }));
  }

  await new Promise((resolve) => server.listen(options.port ?? 0, '127.0.0.1', () => resolve(undefined)));
  fake.port = /** @type {import('node:net').AddressInfo} */ (server.address()).port;
  fake.url = `http://127.0.0.1:${fake.port}`;
  return fake;
}

if (process.argv[1] && fileURLToPath(import.meta.url) === process.argv[1]) {
  const fake = await startFakeGemini({ port: Number(process.argv[2] ?? 0) || 0 });
  console.log(`FAKE Gemini API on ${fake.url} (key ${FAKE_KEY})`);
}
