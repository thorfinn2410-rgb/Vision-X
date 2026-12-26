// @ts-check
// Google Gemini through models.generateContent, the documented REST interface
// (https://aistudio.google.com/api-reference/generate-content, checked
// 2026-12-16). The key goes in the x-goog-api-key header, never in the URL.
//
// Request: systemInstruction, contents[].parts (text, and inlineData
// {mimeType, data} per image), generationConfig {maxOutputTokens,
// thinkingConfig {thinkingLevel}} (thinkingLevel LOW: documented values
// MINIMAL | LOW | MEDIUM | HIGH | XHIGH, "recommended for Gemini 3 or later").
// The whole request is capped at 18 MB (Google: "total request size ... to
// 20MB" for inline data).
//
// Errors are {error: {code, message, status, details}} (Google's error model,
// https://google.aip.dev/193). Mapping, by HTTP status and the documented
// status/code (https://aistudio.google.com/docs/api-errors):
//   400 INVALID_ARGUMENT / FAILED_PRECONDITION  -> AiBadRequest
//       (with google.rpc.ErrorInfo reason API_KEY_INVALID -> AiAuthFailed)
//   401 UNAUTHENTICATED ("authentication")      -> AiAuthFailed
//   402 "payment_required" (prepaid credit)     -> AiQuotaExceeded
//   403 PERMISSION_DENIED                       -> AiPermissionDenied (API_KEY_INVALID -> AiAuthFailed)
//   404 NOT_FOUND / "model_not_found"           -> AiModelNotFound
//   429 RESOURCE_EXHAUSTED: "quota_exceeded" (daily quota), or a
//       google.rpc.QuotaFailure violation of a per-day quota -> AiQuotaExceeded;
//       otherwise ("rate_limit_exceeded", "too_many_requests", per-minute
//       limits, spend limits on their rolling window) -> AiRateLimited
//   500 INTERNAL -> AiServerError, 502/503 UNAVAILABLE -> AiUnavailable,
//   504 DEADLINE_EXCEEDED -> AiProviderTimeout
// Not documented on the Gemini pages (checked 2026-12-16): the exact
// error.details Google sends with a 429 for generateContent. QuotaFailure,
// RetryInfo and ErrorInfo are read as the standard google.rpc detail types.
//
// Retry: at most one, and only for 503/504, or a 429 rate limit whose
// Retry-After (or RetryInfo retryDelay) is at most 10 s, within the deadline.
// Auth, permission, quota and invalid requests are never retried.

import { AiError, messages, retryAfter } from './errors.js';
import { requestJson } from './http.js';

export const GEMINI_BASE_URL = 'https://generativelanguage.googleapis.com';
export const MAX_REQUEST_BYTES = 18 * 1024 * 1024;
export const MAX_OUTPUT_TOKENS = 8192;
export const THINKING_LEVEL = 'LOW';
export const MAX_RETRY_AFTER_S = 10;
const RETRY_5XX_DELAY_MS = 1000;

// FinishReason / BlockReason values (documented enums) by outcome.
const SAFETY = new Set(['SAFETY', 'IMAGE_SAFETY', 'PROHIBITED_CONTENT', 'IMAGE_PROHIBITED_CONTENT', 'SPII', 'BLOCKLIST']);
const RECITATION = new Set(['RECITATION', 'IMAGE_RECITATION']);
const BLOCKED_OTHER = new Set(['OTHER', 'LANGUAGE', 'IMAGE_OTHER']);

/**
 * @typedef {{ mediaType: 'image/jpeg' | 'image/png' | 'image/webp', data: string, label?: string }} AnalyzeImage
 *   data: base64
 * @typedef {{ images: AnalyzeImage[], prompt: string, system: string, signal?: AbortSignal }} AnalyzeInput
 * @typedef {{ text: string, model: string, finishReason: string | null, cutOff: boolean, attempts: number, requestBytes: number }} AnalyzeResult
 * @typedef {{
 *   analyze(apiKey: string, model: string, input: AnalyzeInput, timeoutMs: number): Promise<AnalyzeResult>,
 *   test(apiKey: string, model: string, signal?: AbortSignal): Promise<void>,
 *   checkInternet(signal?: AbortSignal): Promise<number>,
 * }} GeminiProvider
 */

/**
 * @param {{ fetch?: typeof fetch, baseUrl?: string, sleep?: (ms: number, signal?: AbortSignal) => Promise<void> }} [options]
 * @returns {GeminiProvider}
 */
export function createGeminiProvider(options = {}) {
  const base = options.baseUrl ?? GEMINI_BASE_URL;
  const sleep = options.sleep ?? abortableSleep;

  return {
    async analyze(apiKey, model, input, timeoutMs) {
      /** @type {any[]} */
      const parts = [];
      // Each image follows its label (photo name, or video frame and time).
      for (const img of input.images) {
        if (img.label) parts.push({ text: img.label });
        parts.push({ inlineData: { mimeType: img.mediaType, data: img.data } });
      }
      parts.push({ text: input.prompt });
      const body = JSON.stringify({
        systemInstruction: { parts: [{ text: input.system }] },
        contents: [{ role: 'user', parts }],
        generationConfig: { maxOutputTokens: MAX_OUTPUT_TOKENS, thinkingConfig: { thinkingLevel: THINKING_LEVEL } },
      });
      const requestBytes = Buffer.byteLength(body);
      if (requestBytes > MAX_REQUEST_BYTES) throw messages.tooLarge(requestBytes, MAX_REQUEST_BYTES);
      const deadline = Date.now() + timeoutMs;
      for (let attempt = 1; ; attempt++) {
        const remaining = deadline - Date.now();
        if (remaining <= 0) throw messages.timeout();
        const res = await requestJson({
          fetch: options.fetch,
          url: `${base}/v1beta/models/${encodeURIComponent(model)}:generateContent`,
          headers: { 'x-goog-api-key': apiKey },
          body,
          signal: input.signal,
          timeoutMs: remaining,
        });
        if (res.status === 200) return { ...parseGenerateContent(res.body, model), attempts: attempt, requestBytes };
        const err = geminiError(res, model);
        const wait = attempt === 1 ? retryDelayMs(res, err) : null;
        if (wait === null || Date.now() + wait >= deadline - 1000) throw err;
        try {
          await sleep(wait, input.signal);
        } catch {
          throw messages.cancelled();
        }
      }
    },

    async test(apiKey, model, signal) {
      const res = await requestJson({
        fetch: options.fetch,
        method: 'GET',
        url: `${base}/v1beta/models/${encodeURIComponent(model)}`,
        headers: { 'x-goog-api-key': apiKey },
        signal,
        timeoutMs: 15_000,
      });
      if (res.status !== 200) throw geminiError(res, model);
      const methods = res.body?.supportedGenerationMethods;
      if (Array.isArray(methods) && !methods.includes('generateContent')) throw messages.model(model, 200);
    },

    /** A keyless HEAD to the API host; any HTTP answer means reachable. Returns the status. */
    async checkInternet(signal) {
      const deadline = AbortSignal.timeout(10_000);
      const res = await (options.fetch ?? fetch)(`${base}/`, {
        method: 'HEAD',
        signal: signal ? AbortSignal.any([signal, deadline]) : deadline,
        redirect: 'manual',
      });
      await res.body?.cancel().catch(() => {});
      return res.status;
    },
  };
}

/**
 * The one retry: 503/504 after 1 s, or a 429 rate limit after its
 * Retry-After when that is at most 10 s. Null = no retry.
 * @param {import('./http.js').JsonResponse} res @param {AiError} err
 */
function retryDelayMs(res, err) {
  if (res.status === 503 || res.status === 504) return RETRY_5XX_DELAY_MS;
  if (res.status === 429 && err.code === 'AiRateLimited' && err.retryAfterS !== null && err.retryAfterS <= MAX_RETRY_AFTER_S) return err.retryAfterS * 1000;
  return null;
}

/** @param {number} ms @param {AbortSignal} [signal] @returns {Promise<void>} */
function abortableSleep(ms, signal) {
  return new Promise((resolve, reject) => {
    if (signal?.aborted) return reject(new Error('aborted'));
    const timer = setTimeout(() => {
      signal?.removeEventListener('abort', onAbort);
      resolve();
    }, ms);
    const onAbort = () => {
      clearTimeout(timer);
      reject(new Error('aborted'));
    };
    signal?.addEventListener('abort', onAbort, { once: true });
  });
}

/**
 * The answer text, a cut-off (MAX_TOKENS), or a block as a distinct error.
 * @param {any} body @param {string} model
 * @returns {Omit<AnalyzeResult, 'attempts' | 'requestBytes'>}
 */
export function parseGenerateContent(body, model) {
  const blockReason = body?.promptFeedback?.blockReason;
  if (typeof blockReason === 'string' && blockReason) throw blockedError(blockReason);
  const candidate = Array.isArray(body?.candidates) ? body.candidates[0] : null;
  const finish = typeof candidate?.finishReason === 'string' ? candidate.finishReason : null;
  if (finish && (SAFETY.has(finish) || RECITATION.has(finish))) throw blockedError(finish);
  const text = (Array.isArray(candidate?.content?.parts) ? candidate.content.parts : [])
    .filter((/** @type {any} */ p) => typeof p?.text === 'string' && p.thought !== true)
    .map((/** @type {any} */ p) => p.text)
    .join('')
    .trim();
  if (!text) {
    if (finish === 'MAX_TOKENS') throw messages.cutOff();
    if (finish && BLOCKED_OTHER.has(finish)) throw blockedError(finish);
    throw messages.empty();
  }
  return { text, model: typeof body?.modelVersion === 'string' && body.modelVersion ? body.modelVersion : model, finishReason: finish, cutOff: finish === 'MAX_TOKENS' };
}

/** @param {string} reason */
function blockedError(reason) {
  return messages.blocked(SAFETY.has(reason) ? 'safety' : RECITATION.has(reason) ? 'recitation' : 'other', reason);
}

/**
 * @param {import('./http.js').JsonResponse} res @param {string} model
 * @returns {AiError}
 */
export function geminiError(res, model) {
  const e = res.body?.error ?? {};
  const status = String(e.status ?? '').toUpperCase();
  const code = typeof e.code === 'string' ? e.code.toLowerCase() : ''; // documented snake_case codes
  const details = /** @type {any[]} */ (Array.isArray(e.details) ? e.details : []);
  const typeOf = (/** @type {any} */ d) => String(d?.['@type'] ?? '');
  const reasons = details.filter((d) => typeOf(d).endsWith('google.rpc.ErrorInfo')).map((d) => String(d?.reason ?? ''));
  const keyInvalid = reasons.includes('API_KEY_INVALID');
  switch (res.status) {
    case 400:
      return keyInvalid ? messages.auth(400) : messages.bad(400);
    case 401:
      return messages.auth(401);
    case 402:
      return messages.quota(402);
    case 403:
      return keyInvalid ? messages.auth(403) : messages.permission(403);
    case 404:
      return messages.model(model, 404);
    case 429: {
      const violations = details.filter((d) => typeOf(d).endsWith('google.rpc.QuotaFailure')).flatMap((d) => (Array.isArray(d?.violations) ? d.violations : []));
      const perDay = violations.some((/** @type {any} */ v) => /PerDay/.test(`${v?.quotaId ?? ''} ${v?.quotaMetric ?? ''}`));
      if (code === 'quota_exceeded' || status === 'QUOTA_EXCEEDED' || perDay) return messages.quota(429);
      return messages.rate(retryAfter(res.headers) ?? retryInfoSeconds(details));
    }
    case 500:
      return messages.server(500);
    case 502:
    case 503:
      return messages.unavailable(res.status);
    case 504:
      return messages.providerTimeout();
    default:
      return messages.failed(res.status);
  }
}

/** google.rpc.RetryInfo retryDelay ("12s" / "1.5s"), in whole seconds. @param {any[]} details */
function retryInfoSeconds(details) {
  const info = details.find((d) => String(d?.['@type'] ?? '').endsWith('google.rpc.RetryInfo'));
  const m = /^(\d+(?:\.\d+)?)s$/.exec(String(info?.retryDelay ?? ''));
  return m ? Math.min(3600, Math.ceil(Number(m[1]))) : null;
}

export { AiError };
