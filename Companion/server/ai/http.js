// @ts-check
// JSON over HTTPS to Google's documented REST interface, with a deadline,
// cancellation and one safe retry: only when the connection was never made,
// so Google cannot have received (or billed) the request. Retries after an
// HTTP answer are decided by gemini.js.

import { messages, neverSent, transportError } from './errors.js';

/**
 * @typedef {{ status: number, headers: Headers, body: any }} JsonResponse
 * @typedef {{
 *   fetch?: typeof fetch, url: string, method?: 'GET' | 'POST', headers: Record<string, string>,
 *   body?: unknown, signal?: AbortSignal, timeoutMs: number,
 * }} JsonRequest
 */

const MAX_RESPONSE_BYTES = 4 * 1024 * 1024;

/** @param {JsonRequest} req @returns {Promise<JsonResponse>} */
export async function requestJson(req) {
  try {
    return await once(req);
  } catch (err) {
    if (!neverSent(err) || req.signal?.aborted) throw mapped(err, req);
    await new Promise((r) => setTimeout(r, 500));
    try {
      return await once(req);
    } catch (again) {
      throw mapped(again, req);
    }
  }
}

/** @param {JsonRequest} req */
async function once(req) {
  const deadline = AbortSignal.timeout(req.timeoutMs);
  const signal = req.signal ? AbortSignal.any([req.signal, deadline]) : deadline;
  const res = await (req.fetch ?? fetch)(req.url, {
    method: req.method ?? 'POST',
    headers: { Accept: 'application/json', ...(req.body !== undefined ? { 'Content-Type': 'application/json' } : {}), ...req.headers },
    body: req.body === undefined ? undefined : typeof req.body === 'string' ? req.body : JSON.stringify(req.body),
    signal,
    redirect: 'error',
  });
  const raw = await readCapped(res);
  let body = null;
  try {
    body = raw ? JSON.parse(raw) : null;
  } catch {
    body = null; // e.g. an HTML error page from a proxy: handled by status
  }
  return { status: res.status, headers: res.headers, body };
}

/** @param {Response} res */
async function readCapped(res) {
  if (!res.body) return '';
  const reader = res.body.getReader();
  const chunks = [];
  let size = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    size += value.byteLength;
    if (size > MAX_RESPONSE_BYTES) {
      await reader.cancel();
      throw Object.assign(new Error('response too large'), { tooLarge: true });
    }
    chunks.push(value);
  }
  return Buffer.concat(chunks).toString('utf8');
}

/** @param {unknown} err @param {JsonRequest} req */
function mapped(err, req) {
  if (/** @type {any} */ (err)?.tooLarge) return messages.failed('response too large');
  return transportError(err, {
    cancelled: () => req.signal?.aborted === true,
    timedOut: () => /** @type {any} */ (err)?.name === 'TimeoutError' || /** @type {any} */ (err)?.cause?.name === 'TimeoutError',
  });
}
