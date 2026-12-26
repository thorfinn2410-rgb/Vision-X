// @ts-check
// AI jobs: every analysis runs here and is recorded in jobs.json.
//
// Triggers: the glasses' encoder long press (ANALYZE_MEDIA) and the website
// (Prompt Studio, Media library, reruns). One lifecycle for all:
//
//   queued -> waitingMedia -> running -> delivering -> done
//
// and the end states failed, cancelled and deliveryFailed (the answer
// exists, but the OLED did not take it; it can be re-sent). A failure is
// never reported as success.
//
// Each job records an immutable snapshot of the prompt, the media used
// (library keys) and how they were chosen (selectionSource: request |
// manual | profile | default | rerun), the model, timings and durationMs,
// the full answer (never shortened), its summary and summarySource, the
// error, and the delivery state.
//
// Media: an explicit list (the website's request, the one-use manual
// selection, or a rerun), else the prompt's media overrides over the global
// default (the latest N photos and the latest video). Only synced items are
// used; items damaged on the card are skipped; unsynced wanted items are
// downloaded first (sync priority) with a bounded, cancellable wait.
//
// Glasses requests: the dedupe key deviceId:bootId:requestId drops a
// repeated delivery of the same request; while a glasses job is queued or
// running, a new ANALYZE_MEDIA gets "Already analysing" on the OLED (with
// its requestId, which clears the firmware's guard) instead of a new job.
// Every POST /api/display for a glasses job carries its requestId.
//
// OLED: the summary and then the full answer as one page stream
// (server/oled/text.js), sent in windows of the device's displayWindowPages
// (v2) or 6; DISPLAY_PAGE_REQUEST from the glasses loads the next window.

import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { AviError, extractFramesFromFile } from '../media/avi.js';
import { layoutStream, windowFor, windowPagesFor } from '../oled/text.js';
import { GEMINI, isModel } from './catalog.js';
import { AiError } from './errors.js';
import { deriveSummary, parseReply, systemPrompt } from './prompt.js';
import { effectiveMedia, MAX_PROMPT_TEXT } from './prompts.js';
import { MAX_IMAGES } from './service.js';

export const MAX_WAITING = 5;
export const MAX_JOBS_KEPT = 200;
const DISPLAY_RETRIES = 3;
const NOTE_MS = 8000;
export const AUDIO_NOTE = 'Audio is not analyzed: the glasses record video without sound.';
export const ALREADY_ANALYSING = 'Already analysing';

// ---- the OLED requests (also the source of test/fixtures/contract/display_requests.json) ----

/**
 * The page stream of a finished answer: its summary (or one derived from the
 * answer) first, then the full answer.
 * @param {{ summary: string | null, answer: string | null }} job
 */
export function answerLayout(job) {
  const answer = job.answer ?? '';
  return layoutStream(job.summary ?? deriveSummary(answer), answer);
}

/** The window delivered first: page 0 and the pages after it. @param {ReturnType<typeof layoutStream>} layout @param {number} windowPages */
export function firstWindow(layout, windowPages) {
  return windowFor(layout, 0, 0, windowPages);
}

/**
 * The window for the glasses' DISPLAY_PAGE_REQUEST: scrolling back it ends at
 * `page`, otherwise it starts there.
 * @param {ReturnType<typeof layoutStream>} layout @param {number} page @param {number} direction @param {number} windowPages
 */
export function requestedWindow(layout, page, direction, windowPages) {
  return windowFor(layout, page, direction < 0 ? -1 : 1, windowPages);
}

/**
 * How long an answer stays on the OLED: a paged answer at least 60 s while
 * the wearer reads (each scroll restarts it); 0 = until replaced.
 * @param {number} baseMs @param {number} totalPages
 */
export function answerDisplayMs(baseMs, totalPages) {
  return totalPages > 1 && baseMs !== 0 ? Math.max(baseMs, 60_000) : baseMs;
}

/**
 * POST /api/display for one window of an answer (firmware 1.4.0+ answer windows).
 * @param {number} answerId @param {{ text: string, firstPage: number, page: number, totalPages: number }} w
 * @param {number} durationMs @param {number | null} requestId
 */
export function windowBody(answerId, w, durationMs, requestId) {
  return { text: w.text, durationMs, answerId, firstPage: w.firstPage, totalPages: w.totalPages, page: w.page, manual: true, ...(requestId !== null ? { requestId } : {}) };
}

/** POST /api/display for a short note ("Already analysing", an error). @param {string} text @param {number | null} requestId */
export function noteBody(text, requestId) {
  return { text, durationMs: NOTE_MS, ...(requestId !== null ? { requestId } : {}) };
}

/**
 * @typedef {'queued' | 'waitingMedia' | 'running' | 'delivering' | 'done' | 'failed' | 'cancelled' | 'deliveryFailed'} JobState
 * @typedef {'preflight' | 'media' | 'ai' | 'delivery'} ErrorStage
 * @typedef {'request' | 'manual' | 'profile' | 'default' | 'rerun'} SelectionSource
 * @typedef {{ key: string, kind: 'photo' | 'video', name: string, sizeBytes: number,
 *   frames?: Array<{ index: number, timeMs: number }>, totalFrames?: number }} JobMedia
 * @typedef {{ requested: boolean, state: 'none' | 'pending' | 'delivered' | 'failed', answerId: number | null,
 *   totalPages: number, summaryPages: number, windowPages: number | null, attempts: number,
 *   deliveredAt: number | null, error: string | null }} Delivery
 * @typedef {{
 *   version: 2, id: string, trigger: 'glasses' | 'website' | 'rerun' | 'upload', rerunOf: string | null,
 *   requestId: number | null, dedupeKey: string | null,
 *   state: JobState, history: Array<{ state: JobState, at: number }>,
 *   errorStage: ErrorStage | null, errorCode: string | null, errorMessage: string | null,
 *   provider: 'gemini', providerLabel: string, model: string, modelUsed: string | null,
 *   promptId: string | null, promptName: string, promptText: string,
 *   mediaRule: { photos: number, video: boolean, frames: number }, selectionSource: SelectionSource,
 *   requestedKeys: string[] | null, media: JobMedia[], skipped: Array<{ key: string, name: string, reason: string }>,
 *   createdAt: number, startedAt: number | null, mediaReadyAt: number | null, aiStartedAt: number | null,
 *   aiFinishedAt: number | null, finishedAt: number | null, durationMs: number | null, aiMs: number | null,
 *   answer: string | null, summary: string | null, summarySource: 'model' | 'derived' | null,
 *   cutOff: boolean, finishReason: string | null, attempts: number, requestBytes: number | null,
 *   delivery: Delivery, notes: string[],
 * }} Job
 * @typedef {{ keys: string[] | null, hint: { photoId: number | null, videoId: number | null } | null, controller: AbortController }} RunContext
 */

const FINAL = new Set(['done', 'failed', 'cancelled', 'deliveryFailed']);
const ACTIVE = new Set(['queued', 'waitingMedia', 'running', 'delivering']);

export class JobError extends Error {
  /** @param {ErrorStage} stage @param {string} code @param {string} message */
  constructor(stage, code, message) {
    super(message);
    this.stage = stage;
    this.code = code;
  }
}

/** The short OLED text for a failed glasses request. @param {string | null} code */
export function oledError(code) {
  switch (code) {
    case 'AiNotConfigured':
      return 'AI error: no API key on the computer';
    case 'AiAuthFailed':
      return 'AI error: key rejected';
    case 'AiPermissionDenied':
      return 'AI error: access denied';
    case 'AiQuotaExceeded':
      return 'AI error: quota used up';
    case 'AiRateLimited':
      return 'AI error: rate limited, try later';
    case 'AiModelNotFound':
      return 'AI error: model not available';
    case 'AiTimeout':
    case 'AiProviderTimeout':
      return 'AI error: no answer in time';
    case 'AiUnreachable':
      return 'AI error: no internet on computer';
    case 'AiUnavailable':
    case 'AiServerError':
      return 'AI error: service unavailable';
    case 'AiBlocked':
      return 'AI error: request blocked';
    case 'AiCutOff':
      return 'AI error: answer cut off';
    case 'AiEmpty':
      return 'No answer received';
    case 'AiTooLarge':
      return 'AI error: media too large';
    case 'AutoAnswerOff':
      return 'AI answers are off on the computer';
    case 'NoMedia':
      return 'AI error: no photo or video synced';
    case 'MediaDamaged':
    case 'CorruptVideo':
      return 'AI error: media damaged';
    case 'Timeout':
      return 'AI error: media not synced in time';
    case 'QueueFull':
      return 'AI busy: too many requests';
    case 'Cancelled':
      return 'AI request cancelled';
    default:
      return 'AI error: request failed';
  }
}

/** 1.0 job states. */
const STATE_1_0 = /** @type {Record<string, JobState>} */ ({
  QUEUED: 'queued',
  FETCHING_MEDIA: 'waitingMedia',
  PREPARING_MEDIA: 'waitingMedia',
  WAITING_FOR_AI: 'running',
  ANALYZING: 'running',
  DELIVERING_ANSWER: 'delivering',
  COMPLETED: 'done',
  FAILED: 'failed',
  DELIVERY_FAILED: 'deliveryFailed',
  CANCELLED: 'cancelled',
});

export class JobManager {
  /**
   * @param {{
   *   stateDir: string,
   *   ai: import('./service.js').AiService,
   *   prompts: import('./prompts.js').PromptStore,
   *   selection: import('./selection.js').SelectionStore,
   *   library: import('../library/library.js').MediaLibrary,
   *   session: import('../device/session.js').DeviceSession,
   *   settings: () => { autoAnswer: boolean, displayMs: number },
   *   log: (line: string) => void,
   *   now?: () => number,
   * }} options
   */
  constructor(options) {
    this.ai = options.ai;
    this.prompts = options.prompts;
    this.selection = options.selection;
    this.library = options.library;
    this.session = options.session;
    this.settings = options.settings;
    this.log = options.log;
    this.now = options.now ?? Date.now;
    this.file = path.join(options.stateDir, 'jobs.json');
    this.dir = options.stateDir;
    /** @type {Job[]} newest first */
    this.jobs = [];
    /** @type {Array<{ job: Job, ctx: RunContext }>} */
    this.queue = [];
    /** @type {{ job: Job, ctx: RunContext } | null} */
    this.running = null;
    this.stopped = false;
    /** @type {Map<string, AbortController>} re-sends in progress, by job id */
    this.resending = new Map();
    this.nextAnswerId = 1;
    /** @type {Map<number, { layout: ReturnType<typeof layoutStream>, requestId: number | null, windowPages: number }>} recent OLED streams by answer id */
    this.streams = new Map();
    this.saveTimer = /** @type {NodeJS.Timeout | null} */ (null);
    this.load();
    this.onEvent = (/** @type {any} */ e) => this.handleEvent(e);
    this.session.on('event', this.onEvent);
  }

  stop() {
    this.stopped = true;
    this.session.off('event', this.onEvent);
    // A job cut off by the shutdown is recorded as interrupted, exactly as a
    // restart after a crash would record it, never as cancelled by the user.
    for (const j of this.jobs) if (!FINAL.has(j.state)) this.markInterrupted(j);
    for (const q of this.queue) q.ctx.controller.abort();
    this.queue = [];
    this.running?.ctx.controller.abort();
    for (const c of this.resending.values()) c.abort();
    this.flush();
  }

  /** @param {Job} j */
  markInterrupted(j) {
    const delivering = j.state === 'delivering' && j.answer;
    j.state = delivering ? 'deliveryFailed' : 'failed';
    j.history = [...(Array.isArray(j.history) ? j.history : []), { state: j.state, at: this.now() }];
    j.errorStage = delivering ? 'delivery' : j.errorStage ?? 'preflight';
    j.errorCode = 'Interrupted';
    j.errorMessage = 'The gateway stopped while this job was running.';
    j.finishedAt = this.now();
    j.durationMs = j.finishedAt - j.createdAt;
    if (delivering) j.delivery.state = 'failed';
  }

  // ---- persistence -----------------------------------------------------------

  load() {
    /** @type {any} */
    let saved = null;
    try {
      saved = JSON.parse(fs.readFileSync(this.file, 'utf8'));
    } catch {
      /* first start */
    }
    const list = Array.isArray(saved?.jobs) ? saved.jobs : [];
    for (const raw of list.slice(0, MAX_JOBS_KEPT)) {
      if (!raw || typeof raw.id !== 'string' || typeof raw.state !== 'string') continue;
      const j = raw.version === 2 ? /** @type {Job} */ (raw) : fromV1(raw);
      // The gateway stopped while this job ran: say so, never invent an outcome.
      if (!FINAL.has(j.state)) this.markInterrupted(j);
      this.jobs.push(j);
    }
    this.nextAnswerId = Number.isInteger(saved?.nextAnswerId) && saved.nextAnswerId > 0 ? saved.nextAnswerId : 1;
  }

  scheduleSave() {
    if (this.saveTimer) return;
    this.saveTimer = setTimeout(() => {
      this.saveTimer = null;
      this.flush();
    }, 300);
    this.saveTimer.unref?.();
  }

  flush() {
    if (this.saveTimer) {
      clearTimeout(this.saveTimer);
      this.saveTimer = null;
    }
    try {
      fs.mkdirSync(this.dir, { recursive: true, mode: 0o700 });
      const temp = `${this.file}.${process.pid}.tmp`;
      fs.writeFileSync(temp, JSON.stringify({ version: 2, nextAnswerId: this.nextAnswerId, jobs: this.jobs.slice(0, MAX_JOBS_KEPT) }), { mode: 0o600 });
      fs.renameSync(temp, this.file);
    } catch (err) {
      this.log(`jobs: history not saved (${err instanceof Error ? err.message : 'error'})`);
    }
  }

  // ---- queries -----------------------------------------------------------------

  /** A job without its full answer and prompt text (lists, the overview). @param {Job} j */
  static summary(j) {
    const { answer, promptText: _p, ...rest } = j;
    return { ...rest, answerPreview: answer ? answer.slice(0, 160) : null };
  }

  /**
   * Newest first. Filters: promptId, states, triggers (glasses, website,
   * rerun, upload), and createdAt within [from, to] (ms).
   * @param {{ before?: string, limit?: number, promptId?: string, states?: string[], triggers?: string[], from?: number, to?: number }} [query]
   */
  list(query = {}) {
    const limit = Math.max(1, Math.min(200, Math.trunc(query.limit ?? 50) || 50));
    const states = query.states?.length ? new Set(query.states) : null;
    const triggers = query.triggers?.length ? new Set(query.triggers) : null;
    const from = Number.isFinite(query.from) ? /** @type {number} */ (query.from) : null;
    const to = Number.isFinite(query.to) ? /** @type {number} */ (query.to) : null;
    let all = this.jobs.filter(
      (j) =>
        (!query.promptId || j.promptId === query.promptId) &&
        (!states || states.has(j.state)) &&
        (!triggers || triggers.has(j.trigger)) &&
        (from === null || j.createdAt >= from) &&
        (to === null || j.createdAt <= to),
    );
    if (query.before) {
      const at = all.findIndex((j) => j.id === query.before);
      all = at >= 0 ? all.slice(at + 1) : [];
    }
    const page = all.slice(0, limit);
    return { jobs: page.map(JobManager.summary), nextCursor: all.length > limit ? page[page.length - 1].id : null };
  }

  /** @param {string} id */
  get(id) {
    const j = this.jobs.find((x) => x.id === id);
    return j ? structuredClone(j) : null;
  }

  status() {
    const last = this.jobs.find((j) => FINAL.has(j.state)) ?? null;
    return {
      running: this.running ? JobManager.summary(this.running.job) : null,
      waiting: this.queue.length,
      lastJob: last ? JobManager.summary(last) : null,
    };
  }

  // ---- creating jobs ---------------------------------------------------------------

  /**
   * @param {{ trigger: Job['trigger'], rerunOf?: string | null, requestId?: number | null, dedupeKey?: string | null,
   *   model?: unknown, promptId?: string | null, promptText?: string | null, promptName?: string | null,
   *   mediaRule: Job['mediaRule'], selectionSource: SelectionSource, requestedKeys: string[] | null, deliver: boolean }} spec
   * @returns {Job}
   */
  newJob(spec) {
    const model = spec.model === undefined || spec.model === null ? this.ai.model : String(spec.model);
    if (!isModel(model)) throw new AiError('AiBadRequest', 400, `“${String(model).slice(0, 80)}” is not a Gemini model offered here.`);
    const prompt = spec.promptId ? this.prompts.get(spec.promptId) : null;
    const now = this.now();
    return {
      version: 2,
      id: `j${now.toString(36)}${crypto.randomBytes(3).toString('hex')}`,
      trigger: spec.trigger,
      rerunOf: spec.rerunOf ?? null,
      requestId: spec.requestId ?? null,
      dedupeKey: spec.dedupeKey ?? null,
      state: 'queued',
      history: [{ state: 'queued', at: now }],
      errorStage: null,
      errorCode: null,
      errorMessage: null,
      provider: 'gemini',
      providerLabel: GEMINI.label,
      model,
      modelUsed: null,
      promptId: prompt?.id ?? spec.promptId ?? null,
      promptName: spec.promptName ?? prompt?.name ?? 'Custom text',
      promptText: (spec.promptText ?? prompt?.text ?? '').trim(),
      mediaRule: spec.mediaRule,
      selectionSource: spec.selectionSource,
      requestedKeys: spec.requestedKeys,
      media: [],
      skipped: [],
      createdAt: now,
      startedAt: null,
      mediaReadyAt: null,
      aiStartedAt: null,
      aiFinishedAt: null,
      finishedAt: null,
      durationMs: null,
      aiMs: null,
      answer: null,
      summary: null,
      summarySource: null,
      cutOff: false,
      finishReason: null,
      attempts: 0,
      requestBytes: null,
      delivery: { requested: spec.deliver, state: spec.deliver ? 'pending' : 'none', answerId: null, totalPages: 0, summaryPages: 0, windowPages: null, attempts: 0, deliveredAt: null, error: null },
      notes: [],
    };
  }

  /**
   * The media for a new job: the one-use manual selection when set,
   * else the prompt's overrides over the global default.
   * @param {import('./prompts.js').Prompt | null} prompt
   * @returns {{ keys: string[] | null, rule: Job['mediaRule'], source: SelectionSource }}
   */
  chooseMedia(prompt) {
    const e = effectiveMedia(prompt, this.ai.media);
    const rule = { photos: e.photos, video: e.video, frames: e.frames };
    const manual = this.selection.take();
    if (manual) return { keys: manual, rule, source: 'manual' };
    return { keys: null, rule, source: e.source };
  }

  /** @param {Job} job @param {RunContext} ctx */
  enqueue(job, ctx) {
    this.jobs.unshift(job);
    if (this.jobs.length > MAX_JOBS_KEPT) this.jobs.length = MAX_JOBS_KEPT;
    if (this.queue.length >= MAX_WAITING) {
      this.finish(job, 'failed', new JobError('preflight', 'QueueFull', `Too many AI requests are waiting (at most ${MAX_WAITING}). Try again when the current ones finish.`));
      void this.noteFailure(job);
      return job;
    }
    this.queue.push({ job, ctx });
    this.scheduleSave();
    void this.drain();
    return job;
  }

  /**
   * A website job. mediaKeys: exactly these items; otherwise the manual
   * selection, the prompt's overrides or the default.
   * @param {{ mediaKeys?: unknown, promptId?: unknown, promptText?: unknown, model?: unknown, deliverToGlasses?: unknown }} body
   */
  createFromWebsite(body) {
    const promptId = typeof body.promptId === 'string' ? body.promptId : null;
    const promptText = typeof body.promptText === 'string' ? body.promptText : null;
    if (promptId && !this.prompts.get(promptId)) throw new AiError('AiBadRequest', 404, 'No such prompt.');
    const usePrompt = promptId ? this.prompts.get(promptId) : promptText ? null : this.prompts.active();
    if (promptText !== null && (!promptText.trim() || promptText.trim().length > MAX_PROMPT_TEXT)) throw new AiError('AiBadRequest', 400, `The prompt must be 1-${MAX_PROMPT_TEXT} characters.`);
    /** @type {string[] | null} */
    let keys = null;
    if (body.mediaKeys !== undefined) {
      if (!Array.isArray(body.mediaKeys) || body.mediaKeys.length === 0 || body.mediaKeys.length > MAX_IMAGES || !body.mediaKeys.every((k) => typeof k === 'string')) {
        throw new AiError('AiBadRequest', 400, `mediaKeys must list 1-${MAX_IMAGES} library items.`);
      }
      keys = /** @type {string[]} */ (body.mediaKeys);
    }
    if (body.model !== undefined && body.model !== null && !isModel(body.model)) throw new AiError('AiBadRequest', 400, 'This model is not offered here.');
    const chosen = keys ? { keys, rule: ruleOf(usePrompt, this.ai.media), source: /** @type {SelectionSource} */ ('request') } : this.chooseMedia(usePrompt);
    const job = this.newJob({
      trigger: 'website',
      model: body.model,
      promptId: usePrompt?.id ?? null,
      promptText: promptText ?? usePrompt?.text ?? null,
      promptName: promptText !== null ? (usePrompt ? `${usePrompt.name} (edited)` : 'Custom text') : null,
      mediaRule: chosen.rule,
      selectionSource: chosen.source,
      requestedKeys: chosen.keys,
      deliver: body.deliverToGlasses === true,
    });
    return JobManager.summary(this.enqueue(job, { keys: chosen.keys, hint: null, controller: new AbortController() }));
  }

  /** @param {string} id @param {{ model?: unknown, deliverToGlasses?: unknown }} body */
  rerun(id, body = {}) {
    const old = this.jobs.find((j) => j.id === id);
    if (!old) throw new AiError('AiBadRequest', 404, 'No such job.');
    const keys = old.media.map((m) => m.key).filter(Boolean);
    if (keys.length === 0) throw new AiError('AiBadRequest', 409, 'This job used no library media, so it cannot be run again.');
    if (body.model !== undefined && body.model !== null && !isModel(body.model)) throw new AiError('AiBadRequest', 400, 'This model is not offered here.');
    const job = this.newJob({
      trigger: 'rerun',
      rerunOf: old.id,
      model: body.model ?? (isModel(old.model) ? old.model : undefined),
      promptId: old.promptId,
      promptText: old.promptText,
      promptName: old.promptName,
      mediaRule: old.mediaRule,
      selectionSource: 'rerun',
      requestedKeys: keys,
      deliver: body.deliverToGlasses === undefined ? old.delivery.requested && old.trigger !== 'glasses' : body.deliverToGlasses === true,
    });
    return JobManager.summary(this.enqueue(job, { keys, hint: null, controller: new AbortController() }));
  }

  /** @param {string} id */
  cancel(id) {
    const j = this.jobs.find((x) => x.id === id);
    if (!j) throw new AiError('AiBadRequest', 404, 'No such job.');
    if (FINAL.has(j.state)) {
      this.resending.get(id)?.abort();
      return structuredClone(j);
    }
    const queued = this.queue.find((q) => q.job.id === id);
    if (queued) {
      this.queue = this.queue.filter((q) => q !== queued);
      queued.ctx.controller.abort();
      this.finish(j, 'cancelled', new JobError('preflight', 'Cancelled', 'The job was cancelled.'));
      void this.noteFailure(j);
    } else if (this.running?.job.id === id) {
      this.running.ctx.controller.abort(); // run() records cancelled; the media wait and Gemini call stop
    }
    return structuredClone(j);
  }

  /**
   * Sends a finished answer to the OLED again (deliveryFailed, or done).
   * @param {string} id
   */
  async resend(id) {
    const j = this.jobs.find((x) => x.id === id);
    if (!j) throw new AiError('AiBadRequest', 404, 'No such job.');
    if (!FINAL.has(j.state) || this.resending.has(id)) throw new AiError('AiBadRequest', 409, 'This job is still running.');
    if (j.answer === null) throw new AiError('AiBadRequest', 409, 'This job has no answer to send.');
    if (!this.session.deviceLabel() || !this.session.hasCode()) throw new AiError('AiBadRequest', 409, 'The glasses are not connected.');
    const controller = new AbortController();
    this.resending.set(id, controller);
    j.delivery.requested = true;
    j.errorStage = null;
    j.errorCode = null;
    j.errorMessage = null;
    this.setState(j, 'delivering');
    try {
      await this.deliver(j);
      this.finish(j, 'done', null);
    } catch (err) {
      this.failDelivery(j, err);
    } finally {
      this.resending.delete(id);
    }
    return structuredClone(j);
  }

  // ---- the glasses ------------------------------------------------------------------

  /** @param {any} event */
  handleEvent(event) {
    if (event?.event === 'ANALYZE_MEDIA') this.onAnalyzeRequest(event);
    else if (event?.event === 'DISPLAY_PAGE_REQUEST') void this.onPageRequest(event);
  }

  /** @param {any} event */
  onAnalyzeRequest(event) {
    const requestId = Number.isInteger(event.requestId) && event.requestId >= 0 ? event.requestId : null;
    const info = this.session.gateway.info;
    const deviceId = info?.deviceId ?? this.session.deviceLabel() ?? 'unknown';
    const bootId = typeof event.bootId === 'string' ? event.bootId : info?.bootId ?? 'noboot';
    const dedupeKey = requestId === null ? null : `${deviceId}:${bootId}:${requestId}`;
    if (dedupeKey && this.jobs.some((j) => j.dedupeKey === dedupeKey)) {
      this.log(`ANALYZE_MEDIA ${dedupeKey} again: already handled, ignored`);
      return;
    }
    const busy = this.jobs.find((j) => j.trigger === 'glasses' && ACTIVE.has(j.state));
    if (busy) {
      this.log(`ANALYZE_MEDIA ${dedupeKey ?? '(no requestId)'} while job ${busy.id} runs: "${ALREADY_ANALYSING}"`);
      void this.note(ALREADY_ANALYSING, requestId);
      return;
    }
    const prompt = this.prompts.active();
    const chosen = this.chooseMedia(prompt);
    const job = this.newJob({
      trigger: 'glasses',
      requestId,
      dedupeKey,
      promptId: prompt.id,
      mediaRule: chosen.rule,
      selectionSource: chosen.source,
      requestedKeys: chosen.keys,
      deliver: true,
    });
    if (!this.settings().autoAnswer) {
      this.jobs.unshift(job);
      this.finish(job, 'failed', new JobError('preflight', 'AutoAnswerOff', 'Automatic answers for the glasses are turned off in Settings.'));
      void this.noteFailure(job);
      return;
    }
    const hint = {
      photoId: Number.isInteger(event.photoId) && event.photoId > 0 ? event.photoId : null,
      videoId: Number.isInteger(event.videoId) && event.videoId > 0 ? event.videoId : null,
    };
    this.enqueue(job, { keys: chosen.keys, hint, controller: new AbortController() });
  }

  /** @param {any} event */
  async onPageRequest(event) {
    const answerId = Number(event.answerId);
    const page = Number(event.page);
    if (!Number.isInteger(answerId) || answerId < 1 || !Number.isInteger(page) || page < 0) return;
    let stream = this.streams.get(answerId);
    if (!stream) {
      const job = this.jobs.find((j) => j.delivery.answerId === answerId && j.answer !== null);
      if (!job || job.answer === null) return;
      stream = { layout: answerLayout(job), requestId: job.requestId, windowPages: job.delivery.windowPages ?? this.windowPages() };
      this.remember(answerId, stream);
    }
    const w = requestedWindow(stream.layout, page, Number(event.direction), stream.windowPages);
    try {
      await this.sendWindow(answerId, w, this.displayMs(stream.layout.totalPages), stream.requestId);
    } catch (err) {
      this.log(`answer ${answerId}: page ${page + 1} not delivered (${err instanceof Error ? err.message : 'error'})`);
    }
  }

  /** @param {number} answerId @param {{ layout: ReturnType<typeof layoutStream>, requestId: number | null, windowPages: number }} stream */
  remember(answerId, stream) {
    this.streams.set(answerId, stream);
    while (this.streams.size > 20) this.streams.delete(/** @type {number} */ (this.streams.keys().next().value));
  }

  /** The device's window size: displayWindowPages (v2) or 6. */
  windowPages() {
    const info = this.session.gateway.info;
    return windowPagesFor(info && info.apiVersion >= 2 ? info.displayWindowPages : null);
  }

  /** @param {number} totalPages */
  displayMs(totalPages) {
    return answerDisplayMs(this.settings().displayMs, totalPages);
  }

  /**
   * @param {number} answerId @param {{ text: string, firstPage: number, page: number, totalPages: number }} w
   * @param {number} durationMs @param {number | null} requestId
   */
  async sendWindow(answerId, w, durationMs, requestId) {
    const json = windowBody(answerId, w, durationMs, requestId);
    let last = '';
    for (let attempt = 0; attempt < DISPLAY_RETRIES; attempt++) {
      const res = await this.session.deviceFetch({ method: 'POST', path: '/api/display', json });
      if (res.status === 200) return;
      last = `HTTP ${res.status} ${deviceErrorCode(res.body)}`.trim();
      if (res.status !== 409 || deviceErrorCode(res.body) !== 'Busy') break; // only a busy device is worth waiting for
      await new Promise((r) => setTimeout(r, 1000));
    }
    throw new Error(last);
  }

  /** A short text on the OLED (with the glasses' requestId); failures are logged only. @param {string} text @param {number | null} requestId */
  async note(text, requestId) {
    try {
      const res = await this.session.deviceFetch({ method: 'POST', path: '/api/display', json: noteBody(text, requestId) });
      if (res.status !== 200) this.log(`OLED note not shown (HTTP ${res.status})`);
    } catch (err) {
      this.log(`OLED note not shown (${err instanceof Error ? err.message : 'error'})`);
    }
  }

  /** Tells the wearer a glasses request ended without an answer. @param {Job} job */
  async noteFailure(job) {
    if (job.trigger !== 'glasses' || this.stopped) return;
    await this.note(oledError(job.errorCode), job.requestId);
  }

  // ---- running ----------------------------------------------------------------------

  async drain() {
    if (this.running) return;
    for (let next = this.queue.shift(); next; next = this.queue.shift()) {
      this.running = next;
      try {
        await this.run(next.job, next.ctx);
      } catch (err) {
        // run() records every failure; this is a last guard against a bug.
        if (!FINAL.has(next.job.state)) this.finish(next.job, 'failed', new JobError('ai', 'InternalError', err instanceof Error ? err.message : 'Internal error.'));
      } finally {
        this.running = null;
      }
    }
  }

  /** @param {Job} job @param {JobState} state */
  setState(job, state) {
    job.state = state;
    job.history.push({ state, at: this.now() });
    this.scheduleSave();
  }

  /** @param {Job} job @param {'done' | 'failed' | 'deliveryFailed' | 'cancelled'} state @param {JobError | null} err */
  finish(job, state, err) {
    if (this.stopped && FINAL.has(job.state)) return; // already recorded as interrupted
    if (err) {
      job.errorStage = err.stage;
      job.errorCode = err.code;
      job.errorMessage = err.message;
    }
    job.finishedAt = this.now();
    job.durationMs = job.finishedAt - job.createdAt;
    this.setState(job, state);
    this.log(`job ${job.id} (${job.trigger}): ${state}${err ? ` at ${err.stage} (${err.code})` : ''} in ${job.durationMs} ms`);
    this.flush();
  }

  /** @param {Job} job @param {unknown} err */
  failDelivery(job, err) {
    if (this.stopped) return;
    job.delivery.state = 'failed';
    job.delivery.error = err instanceof Error ? err.message : 'The OLED did not accept the answer.';
    this.finish(job, 'deliveryFailed', new JobError('delivery', 'DisplayFailed', `The answer could not be shown on the glasses (${job.delivery.error}). It is kept; re-send it from AI History.`));
  }

  /** @param {Job} job @param {RunContext} ctx */
  async run(job, ctx) {
    const signal = ctx.controller.signal;
    job.startedAt = this.now();
    try {
      // Preflight: the prompt, the key, and the glasses when the answer goes there.
      if (!job.promptText) throw new JobError('preflight', 'NoPrompt', 'The prompt is empty.');
      try {
        await this.ai.requireKey();
      } catch (err) {
        throw toJobError('preflight', err);
      }
      if (job.delivery.requested && (!this.session.deviceLabel() || !this.session.hasCode())) {
        throw new JobError('preflight', 'NotConnected', 'The glasses are not connected, so the answer could not be shown on them.');
      }

      this.setState(job, 'waitingMedia');
      const items = await this.collectMedia(job, ctx, signal);
      const images = await this.prepareMedia(job, items, signal);
      job.mediaReadyAt = this.now();
      if (signal.aborted) throw cancelled();

      this.setState(job, 'running');
      job.aiStartedAt = this.now();
      /** @type {import('./gemini.js').AnalyzeResult} */
      let result;
      try {
        result = await this.ai.analyze({
          model: job.model,
          images,
          prompt: job.promptText,
          system: systemPrompt({ images: images.length, video: job.media.some((m) => m.kind === 'video'), oledSafe: job.delivery.requested }),
          signal,
        });
      } catch (err) {
        throw toJobError('ai', err);
      } finally {
        job.aiFinishedAt = this.now();
        job.aiMs = job.aiFinishedAt - job.aiStartedAt;
      }
      if (signal.aborted) throw cancelled(); // an answer after Cancel is dropped
      const reply = parseReply(result.text);
      job.answer = reply.answer;
      job.summary = reply.summary;
      job.summarySource = reply.summarySource;
      job.modelUsed = result.model;
      job.cutOff = result.cutOff;
      job.finishReason = result.finishReason;
      job.attempts = result.attempts;
      job.requestBytes = result.requestBytes;
      if (result.attempts > 1) job.notes.push('Google Gemini was busy; the request was sent a second time.');
      if (result.cutOff) job.notes.push('Google Gemini stopped at its output limit (MAX_TOKENS), so the answer may end early.');
      if (reply.summarySource === 'derived') job.notes.push('The summary was taken from the answer’s first sentence (the model gave no usable SUMMARY line).');

      if (job.delivery.requested) {
        this.setState(job, 'delivering');
        try {
          await this.deliver(job);
        } catch (err) {
          this.failDelivery(job, err);
          return;
        }
      }
      this.finish(job, 'done', null);
    } catch (err) {
      if (signal.aborted || (err instanceof JobError && (err.code === 'AiCancelled' || err.code === 'Cancelled'))) {
        this.finish(job, 'cancelled', new JobError(job.state === 'waitingMedia' ? 'media' : 'ai', 'Cancelled', 'The job was cancelled.'));
      } else {
        this.finish(job, 'failed', err instanceof JobError ? err : toJobError('ai', err));
      }
      await this.noteFailure(job);
    }
  }

  /**
   * The library items for this job: synced, not damaged on the card.
   * @param {Job} job @param {RunContext} ctx @param {AbortSignal} signal
   * @returns {Promise<import('../library/library.js').Item[]>}
   */
  async collectMedia(job, ctx, signal) {
    const waitMs = this.ai.mediaWaitMs;
    /** @type {import('../library/library.js').Item[]} */
    const items = [];
    /** @param {unknown} err */
    const mediaError = (err) => {
      if (signal.aborted || /** @type {any} */ (err)?.code === 'Cancelled') return cancelled();
      return new JobError('media', String(/** @type {any} */ (err)?.code ?? 'MediaFailed'), err instanceof Error ? err.message : 'The media could not be fetched.');
    };
    /** @param {import('../library/library.js').Item} item @param {string} reason */
    const skip = (item, reason) => {
      job.skipped.push({ key: item.key, name: item.name, reason });
      job.notes.push(`${item.name} was skipped: ${reason}`);
    };
    if (ctx.keys) {
      /** @type {unknown} */
      let lastError = null;
      for (const key of ctx.keys) {
        let item = this.library.get(key);
        if (!item) {
          job.skipped.push({ key, name: key, reason: 'not in the library' });
          job.notes.push('A selected item is no longer in the library and was skipped.');
          continue;
        }
        if (item.status !== 'synced') {
          try {
            item = await this.library.waitSynced(key, waitMs, signal);
          } catch (err) {
            if (signal.aborted || /** @type {any} */ (err)?.code === 'Cancelled') throw cancelled();
            lastError = err;
            skip(item, `not downloaded (${err instanceof Error ? err.message : 'error'})`);
            continue;
          }
        }
        if (item.integrity === 'damaged') {
          skip(item, `damaged on the microSD card (${item.damagedReason ?? 'damaged'})`);
          continue;
        }
        items.push(item);
      }
      if (items.length === 0 && lastError) throw mediaError(lastError);
    } else {
      const rule = job.mediaRule;
      // The glasses named their newest files: they must be in the library
      // before "the latest" is chosen, or an older photo would be analyzed.
      try {
        if (ctx.hint?.photoId && rule.photos > 0) {
          const photo = await this.library.ensure('photo', ctx.hint.photoId, { timeoutMs: waitMs, signal });
          if (photo.integrity === 'damaged') {
            throw new JobError('media', 'MediaDamaged', `The newest photo ${photo.name} is damaged on the microSD card (${photo.damagedReason ?? 'damaged'}). Take another photo.`);
          }
        }
        if (ctx.hint?.videoId && rule.video) {
          const video = await this.library.ensure('video', ctx.hint.videoId, { timeoutMs: waitMs, signal });
          if (video.integrity === 'damaged') skip(video, `damaged on the microSD card (${video.damagedReason ?? 'damaged'})`);
        }
      } catch (err) {
        if (err instanceof JobError) throw err;
        throw mediaError(err);
      }
      items.push(...this.library.latest('photo', rule.photos, { skipDamaged: true }));
      if (rule.video) items.push(...this.library.latest('video', 1, { skipDamaged: true }));
    }
    if (signal.aborted) throw cancelled();
    if (items.length === 0) throw new JobError('media', 'NoMedia', 'There is no usable synced photo or video to analyze. Take a photo (tap) and wait for it to sync.');
    job.media = items.map((i) => ({ key: i.key, kind: i.kind, name: i.name, sizeBytes: i.sizeBytes }));
    this.scheduleSave();
    return items;
  }

  /**
   * Reads the files (async) and samples video frames (the library's AVI
   * limiter, valid frames only, in time order).
   * @param {Job} job @param {import('../library/library.js').Item[]} items @param {AbortSignal} signal
   */
  async prepareMedia(job, items, signal) {
    /** @type {import('./gemini.js').AnalyzeImage[]} */
    const images = [];
    const photos = items.filter((i) => i.kind === 'photo');
    const videos = items.filter((i) => i.kind === 'video');
    /** @param {import('../library/library.js').Item} item @param {string} reason */
    const drop = (item, reason) => {
      job.media = job.media.filter((m) => m.key !== item.key);
      job.skipped.push({ key: item.key, name: item.name, reason });
      job.notes.push(`${item.name} was skipped: ${reason}`);
    };
    for (const [n, item] of photos.entries()) {
      if (signal.aborted) throw cancelled();
      const file = this.library.filePath(item.key);
      if (!file) throw new JobError('media', 'NotSynced', `${item.name} is not in the library any more.`);
      let buf;
      try {
        buf = await fs.promises.readFile(file);
      } catch {
        throw new JobError('media', 'ReadFailed', `${item.name} could not be read from the library.`);
      }
      if (!(buf[0] === 0xff && buf[1] === 0xd8)) {
        drop(item, 'not a valid JPEG');
        continue;
      }
      images.push({ mediaType: 'image/jpeg', data: buf.toString('base64'), label: `Photo ${n + 1} of ${photos.length}: ${item.name}` });
    }
    for (const item of videos) {
      if (signal.aborted) throw cancelled();
      const file = this.library.filePath(item.key);
      if (!file) throw new JobError('media', 'NotSynced', `${item.name} is not in the library any more.`);
      const room = MAX_IMAGES - images.length;
      if (room <= 0) {
        drop(item, `the request already has ${MAX_IMAGES} images`);
        continue;
      }
      const want = Math.min(room, job.mediaRule.frames);
      /** @type {Awaited<ReturnType<typeof extractFramesFromFile>>} */
      let extracted;
      try {
        extracted = await extractFramesFromFile(file, want);
      } catch (err) {
        const reason = err instanceof AviError ? err.message : 'it could not be read';
        if (images.length === 0 && videos.length === 1) throw new JobError('media', 'CorruptVideo', `${item.name} cannot be analyzed: ${reason}`);
        drop(item, reason);
        continue;
      }
      const media = job.media.find((m) => m.key === item.key);
      if (media) {
        media.frames = extracted.frames.map((f) => ({ index: f.index, timeMs: f.timeMs }));
        media.totalFrames = extracted.video.totalFrames;
      }
      const secs = (extracted.durationMs / 1000).toFixed(1);
      for (const [k, f] of extracted.frames.entries()) {
        const intro = k === 0 ? `Video ${item.name} (${secs} s, no audio): ${extracted.frames.length} still frames sampled in time order. ` : '';
        images.push({ mediaType: 'image/jpeg', data: f.jpeg.toString('base64'), label: `${intro}Frame ${k + 1} of ${extracted.frames.length}, at ${(f.timeMs / 1000).toFixed(1)} s` });
      }
      if (extracted.skipped) job.notes.push(`${extracted.skipped} damaged frame(s) of ${item.name} were not used.`);
      job.notes.push(`${item.name}: ${extracted.frames.length} sampled frames of ${extracted.video.totalFrames} sent (${secs} s video).`);
      if (!job.notes.includes(AUDIO_NOTE)) job.notes.push(AUDIO_NOTE);
    }
    if (images.length === 0) throw new JobError('media', 'NoMedia', 'None of the selected media could be used.');
    return images;
  }

  /** Sends the first window of the summary-first page stream. @param {Job} job */
  async deliver(job) {
    const layout = answerLayout(job);
    const answerId = this.nextAnswerId;
    this.nextAnswerId = this.nextAnswerId >= 2_000_000_000 ? 1 : this.nextAnswerId + 1;
    const windowPages = this.windowPages();
    this.remember(answerId, { layout, requestId: job.requestId, windowPages });
    job.delivery = {
      ...job.delivery,
      state: 'pending',
      answerId,
      totalPages: layout.totalPages,
      summaryPages: layout.summaryPages,
      windowPages,
      attempts: job.delivery.attempts + 1,
      error: null,
    };
    if (layout.unsupported > 0 && !job.notes.some((n) => n.includes('OLED font'))) job.notes.push(`${layout.unsupported} character(s) cannot be drawn by the OLED font and show as "?".`);
    if (layout.cutOnDevice) job.notes.push('The answer is longer than the 2000 pages the glasses can page through; the full text is kept here.');
    await this.sendWindow(answerId, firstWindow(layout, windowPages), this.displayMs(layout.totalPages), job.requestId);
    job.delivery.state = 'delivered';
    job.delivery.deliveredAt = this.now();
  }

  /**
   * Exactly what a prompt would send now: the instructions, the user text and
   * the media chosen from the library (nothing is downloaded or consumed).
   * @param {string} promptId
   */
  preview(promptId) {
    const p = this.prompts.get(promptId);
    if (!p) throw new AiError('AiBadRequest', 404, 'No such prompt.');
    const manual = this.selection.get().keys;
    const rule = ruleOf(p, this.ai.media);
    /** @type {string[]} */
    const problems = [];
    /** @type {Array<{ key: string, kind: string, name: string, frames?: number }>} */
    let media;
    let source;
    if (manual.length) {
      source = 'manual';
      media = manual.map((k) => this.library.get(k)).filter((i) => i !== null).map((i) => ({ key: i.key, kind: i.kind, name: i.name, ...(i.kind === 'video' ? { frames: rule.frames } : {}) }));
    } else {
      source = effectiveMedia(p, this.ai.media).source;
      const photos = this.library.latest('photo', rule.photos, { skipDamaged: true });
      const videos = rule.video ? this.library.latest('video', 1, { skipDamaged: true }) : [];
      if (!this.session.deviceLabel()) problems.push('No glasses are connected: the library of the last connected glasses is not used for "latest" until they connect.');
      if (photos.length < rule.photos) problems.push(`Only ${photos.length} of ${rule.photos} photo(s) are synced.`);
      if (rule.video && videos.length === 0) problems.push('No video is synced yet.');
      media = [...photos.map((i) => ({ key: i.key, kind: i.kind, name: i.name })), ...videos.map((i) => ({ key: i.key, kind: i.kind, name: i.name, frames: rule.frames }))];
    }
    const imageCount = media.reduce((n, m) => n + (m.kind === 'video' ? (m.frames ?? 0) : 1), 0);
    return {
      system: systemPrompt({ images: imageCount, video: media.some((m) => m.kind === 'video'), oledSafe: true }),
      user: p.text,
      mediaRule: rule,
      selectionSource: source,
      media,
      problems,
    };
  }
}

/** @param {import('./prompts.js').Prompt | null} prompt @param {import('./service.js').MediaDefaults} defaults */
function ruleOf(prompt, defaults) {
  const e = effectiveMedia(prompt, defaults);
  return { photos: e.photos, video: e.video, frames: e.frames };
}

function cancelled() {
  return new JobError('ai', 'Cancelled', 'The job was cancelled.');
}

/** @param {ErrorStage} stage @param {unknown} err */
function toJobError(stage, err) {
  if (err instanceof JobError) return err;
  if (err instanceof AiError) return new JobError(stage, err.code === 'AiCancelled' ? 'Cancelled' : err.code, err.message);
  return new JobError(stage, 'Failed', err instanceof Error ? err.message : 'The step failed.');
}

/** @param {Buffer} body */
export function deviceErrorCode(body) {
  try {
    return String(JSON.parse(body.toString('utf8'))?.error?.code ?? '');
  } catch {
    return '';
  }
}

/**
 * A 1.0 job record in the 1.1 shape (history only; never run again as is).
 * @param {any} j @returns {Job}
 */
function fromV1(j) {
  const state = STATE_1_0[j.state] ?? /** @type {JobState} */ ('failed');
  const oled = j.oled ?? {};
  return {
    version: 2,
    id: j.id,
    trigger: j.trigger === 'encoder' ? 'glasses' : j.trigger === 'upload' ? 'upload' : j.trigger === 'rerun' ? 'rerun' : 'website',
    rerunOf: j.rerunOf ?? null,
    requestId: Number.isInteger(j.deviceRequestId) ? j.deviceRequestId : null,
    dedupeKey: null,
    state,
    history: (Array.isArray(j.history) ? j.history : []).map((/** @type {any} */ h) => ({ state: STATE_1_0[h.state] ?? 'running', at: h.at })),
    errorStage: j.errorStage === 'prepare' ? 'media' : j.errorStage ?? null,
    errorCode: j.errorCode ?? null,
    errorMessage: j.errorMessage ?? null,
    provider: 'gemini',
    providerLabel: typeof j.providerLabel === 'string' ? j.providerLabel : String(j.provider ?? ''),
    model: String(j.model ?? ''),
    modelUsed: j.modelUsed ?? null,
    promptId: j.promptId ?? null,
    promptName: String(j.promptName ?? ''),
    promptText: String(j.promptText ?? ''),
    mediaRule: { photos: j.mediaRule?.photos ?? 0, video: j.mediaRule?.video === true, frames: j.mediaRule?.maxFrames ?? 8 },
    selectionSource: 'request',
    requestedKeys: null,
    media: Array.isArray(j.media) ? j.media.filter((/** @type {any} */ m) => m && m.key) : [],
    skipped: [],
    createdAt: j.createdAt,
    startedAt: j.startedAt ?? null,
    mediaReadyAt: null,
    aiStartedAt: null,
    aiFinishedAt: null,
    finishedAt: j.finishedAt ?? null,
    durationMs: j.finishedAt && j.createdAt ? j.finishedAt - j.createdAt : null,
    aiMs: null,
    answer: j.answer ?? null,
    summary: null,
    summarySource: null,
    cutOff: j.cutOff === true,
    finishReason: null,
    attempts: 1,
    requestBytes: null,
    delivery: {
      requested: oled.requested === true,
      state: oled.delivered ? 'delivered' : oled.requested ? 'failed' : 'none',
      answerId: oled.answerId ?? null,
      totalPages: oled.totalPages ?? 0,
      summaryPages: 0,
      windowPages: null,
      attempts: oled.requested ? 1 : 0,
      deliveredAt: oled.deliveredAt ?? null,
      error: oled.error ?? null,
    },
    notes: Array.isArray(j.notes) ? j.notes : [],
  };
}
