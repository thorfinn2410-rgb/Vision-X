// @ts-check
// The gateway's AI service: Google Gemini, the selected model, the key
// (credentials.js, the Keychain on macOS), the settings in ai-settings.json,
// and the one place requests to Gemini are made.
//
// Settings (ai-settings.json, no secrets):
//   { version: 2, provider: 'gemini', model, media: {photos, video, frames},
//     timeouts: {analysisS, mediaWaitS}, notices: string[],
//     statuses: {internet, provider, auth} }
// Settings of 1.0 ({provider, models}) are migrated on start; a removed
// provider (OpenAI, Claude) moves to Gemini with a notice, never silently.
//
// Statuses, kept apart and persisted (a gateway problem is never reported as
// a Gemini failure):
//   internet  a keyless HTTPS HEAD to the API host every 60 s and on demand;
//             any HTTP answer counts as reachable
//   provider  whether Gemini answered the last request (any HTTP answer)
//   auth      GET models/{model} with the key: at start, on demand, after
//             a key or model change and after any auth error

import fs from 'node:fs';
import path from 'node:path';
import { CATALOG_CHECKED, GEMINI, isModel, isProvider, REMOVED_PROVIDERS, RETIRED_MODELS } from './catalog.js';
import { CredentialError, KEY_PATTERN } from './credentials.js';
import { AiError, AUTH_CODES, messages } from './errors.js';
import { createGeminiProvider } from './gemini.js';

/**
 * @typedef {import('./catalog.js').ProviderId} ProviderId
 * @typedef {import('./gemini.js').AnalyzeImage} AnalyzeImage
 * @typedef {import('./gemini.js').AnalyzeResult} AnalyzeResult
 * @typedef {import('./gemini.js').GeminiProvider} GeminiProvider
 * @typedef {{ photos: number, video: boolean, frames: number }} MediaDefaults
 * @typedef {{ analysisS: number, mediaWaitS: number }} Timeouts
 * @typedef {{ state: 'unknown' | 'ok' | 'down', at: number | null, httpStatus: number | null, error: string | null }} InternetStatus
 * @typedef {{ state: 'unknown' | 'ok' | 'unavailable' | 'unreachable', at: number | null, httpStatus: number | null, error: string | null }} ProviderStatus
 * @typedef {{ state: 'unknown' | 'noKey' | 'checking' | 'ok' | 'failed' | 'error', at: number | null, model: string | null, code: string | null, message: string | null }} AuthStatus
 * @typedef {{ internet: InternetStatus, provider: ProviderStatus, auth: AuthStatus }} Statuses
 * @typedef {{ version: 2, provider: ProviderId, model: string, media: MediaDefaults, timeouts: Timeouts, notices: string[], statuses: Statuses }} AiSettings
 */

export const MAX_PHOTOS = 6;
export const MAX_FRAMES = 12;
/** Most images in one request: 6 photos and 12 video frames. */
export const MAX_IMAGES = MAX_PHOTOS + MAX_FRAMES;
export const DEFAULT_MEDIA = /** @type {MediaDefaults} */ ({ photos: 3, video: true, frames: 8 });
export const DEFAULT_TIMEOUTS = /** @type {Timeouts} */ ({ analysisS: 90, mediaWaitS: 90 });
export const ANALYSIS_TIMEOUT_RANGE = /** @type {const} */ ([30, 180]);
export const MEDIA_WAIT_RANGE = /** @type {const} */ ([10, 300]);
export const STATUS_INTERVAL_MS = 60_000;

/** @returns {Statuses} */
const freshStatuses = () => ({
  internet: { state: 'unknown', at: null, httpStatus: null, error: null },
  provider: { state: 'unknown', at: null, httpStatus: null, error: null },
  auth: { state: 'unknown', at: null, model: null, code: null, message: null },
});

/** @param {unknown} v @param {number} min @param {number} max */
const intIn = (v, min, max) => Number.isInteger(v) && /** @type {number} */ (v) >= min && /** @type {number} */ (v) <= max;

/**
 * Validates media defaults (photos 0-6, frames 1-12, at least one photo or the video).
 * @param {any} m @returns {MediaDefaults}
 */
export function validateMedia(m) {
  if (!m || typeof m !== 'object') throw new AiError('AiBadRequest', 400, 'media must be {photos, video, frames}.');
  if (!intIn(m.photos, 0, MAX_PHOTOS)) throw new AiError('AiBadRequest', 400, `Photos must be 0-${MAX_PHOTOS}.`);
  if (typeof m.video !== 'boolean') throw new AiError('AiBadRequest', 400, 'video must be true or false.');
  if (!intIn(m.frames, 1, MAX_FRAMES)) throw new AiError('AiBadRequest', 400, `Video frames must be 1-${MAX_FRAMES}.`);
  if (m.photos === 0 && !m.video) throw new AiError('AiBadRequest', 400, 'Include at least one photo or the latest video.');
  return { photos: m.photos, video: m.video, frames: m.frames };
}

export class AiService {
  /**
   * @param {{
   *   stateDir: string,
   *   credentials: import('./credentials.js').CredentialStore,
   *   gemini?: GeminiProvider,
   *   baseUrl?: string,
   *   statusIntervalMs?: number,
   *   legacyEnvKey?: boolean,
   *   log?: (line: string) => void,
   *   now?: () => number,
   * }} options
   *   statusIntervalMs: the internet check period (0: only on demand)
   *   legacyEnvKey: ANTHROPIC_API_KEY is still set in .env (1.0): noticed once
   */
  constructor(options) {
    this.file = path.join(options.stateDir, 'ai-settings.json');
    this.stateDir = options.stateDir;
    this.credentials = options.credentials;
    this.gemini = options.gemini ?? createGeminiProvider({ baseUrl: options.baseUrl });
    this.statusIntervalMs = options.statusIntervalMs ?? STATUS_INTERVAL_MS;
    this.log = options.log ?? (() => {});
    this.now = options.now ?? Date.now;
    this.timer = /** @type {NodeJS.Timeout | null} */ (null);
    /** @type {Promise<void> | null} */
    this.authCheck = null;
    /** @type {Promise<void> | null} */
    this.internetCheck = null;
    this.stopped = false;
    this.settings = this.loadSettings(options.legacyEnvKey === true);
  }

  // ---- settings ----------------------------------------------------------------

  /** @param {boolean} legacyEnvKey @returns {AiSettings} */
  loadSettings(legacyEnvKey) {
    /** @type {any} */
    let saved = null;
    try {
      saved = JSON.parse(fs.readFileSync(this.file, 'utf8'));
    } catch {
      /* first start */
    }
    /** @type {string[]} */
    const notices = Array.isArray(saved?.notices) ? saved.notices.filter((/** @type {unknown} */ n) => typeof n === 'string').slice(0, 10) : [];
    const notice = (/** @type {string} */ n) => {
      if (!notices.includes(n)) notices.push(n);
    };
    // 1.0: {provider, models: {gemini, openai, anthropic}}
    let model = typeof saved?.model === 'string' ? saved.model : typeof saved?.models?.gemini === 'string' ? saved.models.gemini : GEMINI.defaultModel;
    if (saved && typeof saved.provider === 'string' && !isProvider(saved.provider)) {
      const label = REMOVED_PROVIDERS[saved.provider] ?? saved.provider.slice(0, 20);
      notice(`${label} is no longer supported: the AI provider is now Google Gemini (${isModel(model) ? model : GEMINI.defaultModel}). Add a Gemini API key in Connection & AI Settings if none is saved. The ${label} key was left in the key store, unused.`);
    } else if (!saved && legacyEnvKey) {
      notice('ANTHROPIC_API_KEY in .env is no longer used: VisionX now uses Google Gemini. Add a Gemini API key in Connection & AI Settings.');
    }
    if (RETIRED_MODELS[model]) {
      notice(`The saved model ${model} is no longer offered by Google; it was replaced with ${RETIRED_MODELS[model]}.`);
      model = RETIRED_MODELS[model];
    } else if (!isModel(model)) {
      if (saved) notice(`The saved model ${String(model).slice(0, 60)} is not offered any more; ${GEMINI.defaultModel} is selected instead.`);
      model = GEMINI.defaultModel;
    }
    /** @type {MediaDefaults} */
    let media = DEFAULT_MEDIA;
    try {
      if (saved?.media) media = validateMedia(saved.media);
    } catch {
      media = DEFAULT_MEDIA;
    }
    const t = saved?.timeouts ?? {};
    /** @type {Timeouts} */
    const timeouts = {
      analysisS: intIn(t.analysisS, ...ANALYSIS_TIMEOUT_RANGE) ? t.analysisS : DEFAULT_TIMEOUTS.analysisS,
      mediaWaitS: intIn(t.mediaWaitS, ...MEDIA_WAIT_RANGE) ? t.mediaWaitS : DEFAULT_TIMEOUTS.mediaWaitS,
    };
    const statuses = freshStatuses();
    for (const k of /** @type {const} */ (['internet', 'provider', 'auth'])) {
      const s = saved?.statuses?.[k];
      if (s && typeof s === 'object' && typeof s.state === 'string') Object.assign(statuses[k], s);
    }
    if (statuses.auth.state === 'checking') statuses.auth.state = 'unknown';
    /** @type {AiSettings} */
    const settings = { version: 2, provider: 'gemini', model, media, timeouts, notices, statuses };
    if (!saved || saved.version !== 2 || notices.length !== (saved.notices?.length ?? 0) || model !== saved.model) {
      queueMicrotask(() => this.saveQuietly());
    }
    return settings;
  }

  saveSettings() {
    fs.mkdirSync(this.stateDir, { recursive: true, mode: 0o700 });
    const temp = `${this.file}.${process.pid}.tmp`;
    fs.writeFileSync(temp, JSON.stringify(this.settings, null, 2), { mode: 0o600 });
    fs.renameSync(temp, this.file);
  }

  saveQuietly() {
    try {
      this.saveSettings();
    } catch (err) {
      this.log(`AI settings not saved (${err instanceof Error ? err.message : 'error'})`);
    }
  }

  get model() {
    return this.settings.model;
  }

  get media() {
    return { ...this.settings.media };
  }

  get analysisTimeoutMs() {
    return this.settings.timeouts.analysisS * 1000;
  }

  get mediaWaitMs() {
    return this.settings.timeouts.mediaWaitS * 1000;
  }

  /** The active provider and model (one provider since 1.1). */
  selection() {
    return { provider: /** @type {ProviderId} */ ('gemini'), model: this.settings.model };
  }

  /**
   * {model?, media?, timeouts?, provider?} from Settings (this computer only).
   * @param {{ provider?: unknown, model?: unknown, media?: unknown, timeouts?: any }} change
   */
  setSettings(change) {
    if (change.provider !== undefined && !isProvider(change.provider)) throw new AiError('AiBadRequest', 400, 'Only Google Gemini is supported.');
    const next = structuredClone(this.settings);
    if (change.model !== undefined) {
      if (!isModel(change.model)) throw new AiError('AiBadRequest', 400, `“${String(change.model).slice(0, 80)}” is not a Gemini model offered here.`);
      next.model = change.model;
    }
    if (change.media !== undefined) next.media = validateMedia(change.media);
    if (change.timeouts !== undefined) {
      const t = change.timeouts ?? {};
      if (t.analysisS !== undefined) {
        if (!intIn(t.analysisS, ...ANALYSIS_TIMEOUT_RANGE)) throw new AiError('AiBadRequest', 400, `The analysis timeout must be ${ANALYSIS_TIMEOUT_RANGE[0]}-${ANALYSIS_TIMEOUT_RANGE[1]} s.`);
        next.timeouts.analysisS = t.analysisS;
      }
      if (t.mediaWaitS !== undefined) {
        if (!intIn(t.mediaWaitS, ...MEDIA_WAIT_RANGE)) throw new AiError('AiBadRequest', 400, `The media wait must be ${MEDIA_WAIT_RANGE[0]}-${MEDIA_WAIT_RANGE[1]} s.`);
        next.timeouts.mediaWaitS = t.mediaWaitS;
      }
    }
    const modelChanged = next.model !== this.settings.model;
    this.settings = next;
    this.saveSettings();
    this.log(`AI settings: ${next.model}, media ${next.media.photos} photo(s)${next.media.video ? ` + video (${next.media.frames} frames)` : ''}, timeouts ${next.timeouts.analysisS} s / ${next.timeouts.mediaWaitS} s`);
    if (modelChanged) void this.checkAuth();
  }

  dismissNotices() {
    this.settings.notices = [];
    this.saveQuietly();
  }

  // ---- the key -------------------------------------------------------------------

  /** @returns {Promise<string | null>} errors reading the store propagate */
  async key() {
    return this.credentials.get('gemini');
  }

  async isConfigured() {
    try {
      return (await this.key()) !== null;
    } catch {
      return false;
    }
  }

  /** @param {unknown} provider @param {unknown} key */
  async setKey(provider, key) {
    if (!isProvider(provider)) throw new AiError('AiBadRequest', 400, 'Only a Google Gemini key can be saved.');
    const k = typeof key === 'string' ? key.trim() : '';
    if (!KEY_PATTERN.test(k)) throw new AiError('AiBadRequest', 400, 'That does not look like an API key (16–512 letters, digits, “-”, “_” or “.”).');
    await this.credentials.set('gemini', k);
    this.setStatus('auth', { state: 'unknown', at: this.now(), model: this.model, code: null, message: null });
    this.log(`AI key saved for gemini (${this.credentials.kind})`); // never the key
    void this.checkAuth();
  }

  /** @param {unknown} provider */
  async clearKey(provider) {
    if (!isProvider(provider)) throw new AiError('AiBadRequest', 400, 'Only a Google Gemini key can be removed.');
    await this.credentials.clear('gemini');
    this.setStatus('auth', { state: 'noKey', at: this.now(), model: this.model, code: null, message: null });
    this.log('AI key removed for gemini');
  }

  /** The key, or AiNotConfigured. */
  async requireKey() {
    let key;
    try {
      key = await this.key();
    } catch (err) {
      throw new AiError('AiNotConfigured', 503, err instanceof CredentialError ? err.message : 'The key store could not be read.');
    }
    if (!key) throw new AiError('AiNotConfigured', 503, 'No API key is saved for Google Gemini. Add one in Connection & AI Settings.');
    return key;
  }

  // ---- statuses --------------------------------------------------------------------

  /**
   * @template {keyof Statuses} K @param {K} which @param {Statuses[K]} value
   */
  setStatus(which, value) {
    const before = JSON.stringify(this.settings.statuses[which]);
    this.settings.statuses[which] = value;
    if (JSON.stringify(value) !== before) this.saveQuietly();
  }

  statuses() {
    return structuredClone(this.settings.statuses);
  }

  /** Starts the periodic internet check and the startup key check. */
  start() {
    this.stopped = false;
    void this.checkInternet();
    void this.checkAuth();
    if (this.statusIntervalMs > 0 && !this.timer) {
      this.timer = setInterval(() => void this.checkInternet(), this.statusIntervalMs);
      this.timer.unref?.();
    }
  }

  stop() {
    this.stopped = true;
    if (this.timer) clearInterval(this.timer);
    this.timer = null;
  }

  /** Internet: keyless HEAD to the API host. Joins a check in progress. */
  checkInternet() {
    this.internetCheck ??= (async () => {
      try {
        const status = await this.gemini.checkInternet();
        this.setStatus('internet', { state: 'ok', at: this.now(), httpStatus: status, error: null });
      } catch (err) {
        this.setStatus('internet', { state: 'down', at: this.now(), httpStatus: null, error: `The Gemini API host cannot be reached (${errText(err)}).` });
      } finally {
        this.internetCheck = null;
      }
    })();
    return this.internetCheck;
  }

  /** Auth: GET models/{model} with the key (no tokens are generated). Joins a check in progress. */
  checkAuth() {
    this.authCheck ??= (async () => {
      const model = this.model;
      try {
        let key;
        try {
          key = await this.key();
        } catch (err) {
          this.setStatus('auth', { state: 'error', at: this.now(), model, code: 'CredentialStoreError', message: errText(err) });
          return;
        }
        if (!key) {
          this.setStatus('auth', { state: 'noKey', at: this.now(), model, code: null, message: null });
          return;
        }
        this.settings.statuses.auth = { ...this.settings.statuses.auth, state: 'checking' };
        try {
          await this.gemini.test(key, model);
          this.providerAnswered(200);
          this.setStatus('auth', { state: 'ok', at: this.now(), model, code: null, message: null });
        } catch (err) {
          this.recordOutcome(err);
          const e = err instanceof AiError ? err : null;
          const failed = e !== null && (AUTH_CODES.has(e.code) || e.code === 'AiModelNotFound');
          this.setStatus('auth', { state: failed ? 'failed' : 'error', at: this.now(), model, code: e?.code ?? 'AiFailed', message: e?.message ?? 'The check failed.' });
        }
      } finally {
        this.authCheck = null;
      }
    })();
    return this.authCheck;
  }

  /** On demand (Settings, the overview): all checks. */
  async refreshStatuses() {
    await Promise.all([this.checkInternet(), this.checkAuth()]);
    return this.statuses();
  }

  /** @param {number} httpStatus */
  providerAnswered(httpStatus) {
    const state = httpStatus >= 500 ? 'unavailable' : 'ok';
    this.setStatus('provider', { state, at: this.now(), httpStatus, error: state === 'ok' ? null : `Google Gemini answered HTTP ${httpStatus}.` });
  }

  /**
   * Records what a Gemini call says about the provider: an HTTP answer means
   * reachable; a connection failure means unreachable. Local failures (no
   * key, too large, cancelled, our own deadline) change nothing.
   * @param {unknown} err
   */
  recordOutcome(err) {
    if (!(err instanceof AiError)) return;
    if (err.httpStatus !== null) this.providerAnswered(err.httpStatus);
    else if (err.code === 'AiUnreachable') this.setStatus('provider', { state: 'unreachable', at: this.now(), httpStatus: null, error: err.message });
    else if (err.code === 'AiBlocked' || err.code === 'AiCutOff' || err.code === 'AiEmpty') this.providerAnswered(200);
    if (AUTH_CODES.has(err.code)) void this.checkAuth();
  }

  // ---- requests ----------------------------------------------------------------------

  /**
   * Key and model test (Settings → Test connection): the model lookup.
   * @param {unknown} model @param {AbortSignal} [signal]
   */
  async test(model, signal) {
    const m = model === undefined ? this.model : model;
    if (!isModel(m)) throw new AiError('AiBadRequest', 400, 'This model is not offered here. Choose one in Settings.');
    const key = await this.requireKey();
    try {
      await this.gemini.test(key, m, signal);
    } catch (err) {
      this.recordOutcome(err);
      if (m === this.model && err instanceof AiError && err.code !== 'AiCancelled') {
        const failed = AUTH_CODES.has(err.code) || err.code === 'AiModelNotFound';
        this.setStatus('auth', { state: failed ? 'failed' : 'error', at: this.now(), model: m, code: err.code, message: err.message });
      }
      throw err;
    }
    this.providerAnswered(200);
    if (m === this.model) this.setStatus('auth', { state: 'ok', at: this.now(), model: m, code: null, message: null });
    return { provider: 'gemini', model: m };
  }

  /**
   * The one place an analysis request is made (every job).
   * @param {{ model: string, images: AnalyzeImage[], prompt: string, system: string, signal?: AbortSignal, timeoutMs?: number }} request
   * @returns {Promise<AnalyzeResult>}
   */
  async analyze(request) {
    if (!isModel(request.model)) throw new AiError('AiBadRequest', 400, 'This model is not offered here. Choose one in Settings.');
    if (request.images.length > MAX_IMAGES) throw new AiError('AiBadRequest', 400, `At most ${MAX_IMAGES} images can be sent in one request (${request.images.length} were selected).`);
    const key = await this.requireKey();
    try {
      const result = await this.gemini.analyze(key, request.model, { images: request.images, prompt: request.prompt, system: request.system, signal: request.signal }, request.timeoutMs ?? this.analysisTimeoutMs);
      this.providerAnswered(200);
      return result;
    } catch (err) {
      this.recordOutcome(err);
      throw err;
    }
  }

  // ---- what the browser may know -------------------------------------------------------

  /** Never a key, only whether one is set. */
  async status() {
    /** @type {string | null} */
    let keyError = null;
    let configured = false;
    try {
      configured = (await this.key()) !== null;
    } catch (err) {
      keyError = err instanceof CredentialError ? err.message : 'The key store could not be read.';
    }
    const auth = this.settings.statuses.auth;
    const test = auth.model === this.model && (auth.state === 'ok' || auth.state === 'failed' || auth.state === 'error') && auth.at !== null
      ? { ok: auth.state === 'ok', model: auth.model, at: auth.at, code: auth.code, message: auth.message }
      : null;
    const gemini = {
      id: /** @type {ProviderId} */ ('gemini'),
      label: GEMINI.label,
      company: GEMINI.company,
      keyPage: GEMINI.keyPage,
      models: GEMINI.models,
      model: this.model,
      configured,
      keySource: configured ? this.credentials.kind : null,
      keyError,
      test,
    };
    return {
      provider: gemini.id,
      providerLabel: GEMINI.label,
      model: this.model,
      configured,
      providers: [gemini],
      storage: { kind: this.credentials.kind, location: this.credentials.location },
      media: this.media,
      timeouts: { ...this.settings.timeouts },
      limits: {
        timeoutS: this.settings.timeouts.analysisS,
        maxImages: MAX_IMAGES,
        maxPhotos: MAX_PHOTOS,
        maxFrames: MAX_FRAMES,
        analysisTimeoutS: ANALYSIS_TIMEOUT_RANGE,
        mediaWaitS: MEDIA_WAIT_RANGE,
      },
      statuses: this.statuses(),
      catalogChecked: CATALOG_CHECKED,
      notices: [...this.settings.notices],
    };
  }
}

/** @param {unknown} err */
function errText(err) {
  if (err instanceof AiError || err instanceof CredentialError) return err.message;
  const e = /** @type {any} */ (err);
  return String(e?.cause?.code ?? e?.code ?? e?.name ?? 'error');
}

export { messages };
