// @ts-check
// The AI error type. Messages are written here, never copied from Google's
// response: those can quote part of the API key or the request.

/**
 * @typedef {'AiNotConfigured' | 'AiAuthFailed' | 'AiPermissionDenied' | 'AiModelNotFound' | 'AiRateLimited'
 *   | 'AiQuotaExceeded' | 'AiBadRequest' | 'AiTooLarge' | 'AiTimeout' | 'AiUnreachable' | 'AiUnavailable'
 *   | 'AiServerError' | 'AiProviderTimeout' | 'AiBlocked' | 'AiCutOff' | 'AiEmpty' | 'AiCancelled' | 'AiBusy' | 'AiFailed'} AiErrorCode
 */

export const WHO = 'Google Gemini';

export class AiError extends Error {
  /**
   * @param {AiErrorCode} code @param {number} status HTTP status for the browser
   * @param {string} message @param {{ retryAfterS?: number | null, category?: string | null, httpStatus?: number | null }} [extra]
   *   httpStatus: Google's HTTP status, when Google answered (the provider was reachable)
   */
  constructor(code, status, message, extra = {}) {
    super(message);
    this.name = 'AiError';
    this.code = code;
    this.status = status;
    this.retryAfterS = extra.retryAfterS ?? null;
    this.category = extra.category ?? null;
    this.httpStatus = extra.httpStatus ?? null;
  }
}

/** Codes that say the key itself is the problem (the auth status is re-checked). */
export const AUTH_CODES = new Set(['AiAuthFailed', 'AiPermissionDenied']);

/** Error constructors. `httpStatus` is Google's answer, when there was one. */
export const messages = {
  /** @param {number} [httpStatus] */
  auth: (httpStatus) => new AiError('AiAuthFailed', 502, `${WHO} rejected the API key (missing, invalid or expired). Check or replace it in Connection & AI Settings.`, { httpStatus }),
  /** @param {number} [httpStatus] */
  permission: (httpStatus) =>
    new AiError('AiPermissionDenied', 502, `${WHO} refused access: this key or project may not use this model, the project is restricted, needs verification or billing, or the key was blocked.`, { httpStatus }),
  /** @param {string} model @param {number} [httpStatus] */
  model: (model, httpStatus) => new AiError('AiModelNotFound', 502, `${WHO} does not offer the model “${model}” to this key. Choose another model in Connection & AI Settings.`, { httpStatus }),
  /** @param {number | null} retryAfterS */
  rate: (retryAfterS) =>
    new AiError('AiRateLimited', 429, `${WHO} is rate limiting requests (per-minute limit). Wait${retryAfterS ? ` ${retryAfterS} s` : ' a minute'} and try again.`, { retryAfterS, httpStatus: 429 }),
  /** @param {number} [httpStatus] */
  quota: (httpStatus = 429) =>
    new AiError('AiQuotaExceeded', 429, `The ${WHO} project has used up its quota (daily limit, spend limit or prepaid credit). Retrying will not help until it resets or is raised in Google AI Studio.`, { httpStatus }),
  /** @param {number} [httpStatus] */
  bad: (httpStatus = 400) => new AiError('AiBadRequest', 400, `${WHO} could not use this request (invalid argument or a billing precondition). Try fewer or other media, or a shorter prompt.`, { httpStatus }),
  /** @param {number} bytes @param {number} limit */
  tooLarge: (bytes, limit) =>
    new AiError('AiTooLarge', 413, `The request would be ${(bytes / 1048576).toFixed(1)} MB; at most ${Math.round(limit / 1048576)} MB can be sent inline (Google's limit is 20 MB). Choose fewer photos or video frames.`),
  /** Our own deadline. */
  timeout: () => new AiError('AiTimeout', 504, `${WHO} did not answer in time. The request was stopped; you can try again.`),
  unreachable: () => new AiError('AiUnreachable', 502, `${WHO} cannot be reached. Check this computer’s internet connection.`),
  /** @param {number} [httpStatus] */
  unavailable: (httpStatus = 503) => new AiError('AiUnavailable', 503, `${WHO} is temporarily overloaded or unavailable. Try again later.`, { httpStatus }),
  /** @param {number} [httpStatus] */
  server: (httpStatus = 500) => new AiError('AiServerError', 502, `${WHO} had an internal error. Try again later.`, { httpStatus }),
  /** Google's own deadline (504 DEADLINE_EXCEEDED). */
  providerTimeout: () => new AiError('AiProviderTimeout', 504, `${WHO} did not finish within its deadline. Try again, perhaps with fewer media.`, { httpStatus: 504 }),
  /** @param {'safety' | 'recitation' | 'other'} kind @param {string} category */
  blocked: (kind, category) =>
    new AiError(
      'AiBlocked',
      422,
      kind === 'safety'
        ? `${WHO} blocked this request or answer for safety reasons (${category}).`
        : kind === 'recitation'
          ? `${WHO} stopped the answer because it would recite protected content (${category}).`
          : `${WHO} blocked this request (${category}).`,
      { category },
    ),
  cutOff: () => new AiError('AiCutOff', 502, `${WHO} used up its output limit before writing any answer text.`),
  /** @param {number | string} status */
  failed: (status) => new AiError('AiFailed', 502, `${WHO} returned an error (HTTP ${status}).`, { httpStatus: typeof status === 'number' ? status : null }),
  empty: () => new AiError('AiEmpty', 502, `${WHO} returned no answer text.`),
  cancelled: () => new AiError('AiCancelled', 499, 'The request was cancelled.'),
};

/** Seconds from a Retry-After header (seconds form only), capped. @param {Headers | undefined} headers */
export function retryAfter(headers) {
  const v = Number.parseInt(headers?.get('retry-after') ?? '', 10);
  return Number.isFinite(v) && v >= 0 ? Math.min(v, 3600) : null;
}

/**
 * True when the request certainly never reached Google (DNS failure,
 * connection refused): the only transport error retried automatically.
 * @param {unknown} err
 */
export function neverSent(err) {
  for (let e = /** @type {any} */ (err), depth = 0; e && depth < 5; e = e.cause, depth++) {
    if (['ENOTFOUND', 'EAI_AGAIN', 'ECONNREFUSED'].includes(e.code)) return true;
  }
  return false;
}

/**
 * Maps fetch() failures (no HTTP response) to AiError.
 * @param {unknown} err @param {{ timedOut: () => boolean, cancelled: () => boolean }} why
 */
export function transportError(err, why) {
  if (err instanceof AiError) return err;
  if (why.cancelled()) return messages.cancelled();
  if (why.timedOut()) return messages.timeout();
  return messages.unreachable();
}
