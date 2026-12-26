// @ts-check
// /ai/*: Google Gemini settings, statuses, Prompt Studio, the manual media
// selection and jobs.
//
//   GET    /ai/status               model, key set or not (never a key), media defaults, timeouts, statuses
//   POST   /ai/statuses/refresh     internet and key checks now
//   POST   /ai/settings             {model?, media?, timeouts?}       this computer only
//   POST   /ai/keys/gemini          {apiKey}                          this computer only
//   DELETE /ai/keys/gemini                                            this computer only
//   POST   /ai/test                 {model?}  model lookup with the key   this computer only
//   DELETE /ai/notices              dismiss the notices
//   /ai/prompts...                  Prompt Studio (docs/V1_RELEASE_API.md)
//   GET|PUT|DELETE /ai/selection    the one-use manual media selection {keys}
//   /ai/jobs...                     jobs and history, cancel, rerun, resend
//     GET /ai/jobs?limit=&before=&promptId=&state=a,b&trigger=glasses,website&from=<ms>&to=<ms>
//
// Every route needs this computer or the pairing code (localOrPaired);
// keys, settings and the key test are this computer only, even in LAN mode.
// There is no upload-and-analyze route: every analysis is a job.

import express from 'express';
import { errorBody, peerAllowed } from '../security.js';
import { CredentialError } from './credentials.js';
import { AiError } from './errors.js';

const JOB_STATES = new Set(['queued', 'waitingMedia', 'running', 'delivering', 'done', 'failed', 'deliveryFailed', 'cancelled']);
const JOB_TRIGGERS = new Set(['glasses', 'website', 'rerun', 'upload']);

/** A comma-separated query list, known values only. @param {unknown} value @param {Set<string>} known */
function listParam(value, known) {
  if (typeof value !== 'string' || !value) return undefined;
  const list = value.split(',').filter((v) => known.has(v));
  return list.length ? list : undefined;
}

/** @param {unknown} value */
function numberParam(value) {
  const n = typeof value === 'string' && value ? Number(value) : Number.NaN;
  return Number.isFinite(n) ? n : undefined;
}

/** @param {import('express').Request} req */
export function fromThisComputer(req) {
  return peerAllowed(req.socket.remoteAddress, false);
}

/** @param {import('express').Response} res @param {unknown} err @param {string} fallback */
function sendError(res, err, fallback) {
  if (err instanceof AiError) {
    if (err.retryAfterS !== null) res.setHeader('Retry-After', String(err.retryAfterS));
    res.status(err.status).json(errorBody(err.code, err.message, { ...(err.retryAfterS !== null ? { retryAfterS: err.retryAfterS } : {}), ...(err.category ? { category: err.category } : {}) }));
  } else if (err instanceof CredentialError) {
    res.status(500).json(errorBody('CredentialStoreError', err.message));
  } else {
    res.status(500).json(errorBody('AiFailed', fallback));
  }
}

/**
 * @param {{ ai: import('./service.js').AiService, log: (line: string) => void,
 *   prompts: import('./prompts.js').PromptStore, jobs: import('./jobs.js').JobManager,
 *   selection: import('./selection.js').SelectionStore,
 *   access: import('express').RequestHandler, isLocal?: (req: import('express').Request) => boolean }} options
 */
export function aiRoutes({ ai, log, prompts, jobs, selection, access, isLocal = fromThisComputer }) {
  const router = express.Router();
  router.use((_req, res, next) => {
    res.setHeader('Cache-Control', 'no-store');
    next();
  });
  router.use(access);
  router.use(express.json({ limit: '64kb' }));

  /** @type {import('express').RequestHandler} */
  const localOnly = (req, res, next) => {
    if (isLocal(req)) return next();
    res.status(403).json(errorBody('LocalOnly', 'AI keys, settings and the connection test are only available on the computer running the website’s server.'));
  };

  /** @param {import('express').Response} res @param {() => unknown} work @param {number} [status] */
  const reply = (res, work, status = 200) => {
    try {
      res.status(status).json(work());
    } catch (err) {
      sendError(res, err, 'The request failed.');
    }
  };
  /** @param {import('express').Response} res @param {() => Promise<unknown>} work @param {string} fallback */
  const replyAsync = async (res, work, fallback) => {
    try {
      res.json(await work());
    } catch (err) {
      sendError(res, err, fallback);
    }
  };

  router.get('/status', async (_req, res) => {
    res.json(await ai.status());
  });

  router.post('/statuses/refresh', (_req, res) => replyAsync(res, () => ai.refreshStatuses(), 'The checks failed.'));

  router.post('/settings', localOnly, (req, res) =>
    replyAsync(
      res,
      async () => {
        ai.setSettings({ provider: req.body?.provider, model: req.body?.model, media: req.body?.media, timeouts: req.body?.timeouts });
        return ai.status();
      },
      'The AI settings could not be saved.',
    ),
  );

  router.post('/keys/:provider', localOnly, (req, res) =>
    replyAsync(
      res,
      async () => {
        await ai.setKey(req.params.provider, req.body?.apiKey);
        return ai.status();
      },
      'The key could not be saved.',
    ),
  );

  router.delete('/keys/:provider', localOnly, (req, res) =>
    replyAsync(
      res,
      async () => {
        await ai.clearKey(req.params.provider);
        return ai.status();
      },
      'The key could not be removed.',
    ),
  );

  router.post('/test', localOnly, async (req, res) => {
    const controller = abortOnClose(res);
    const started = Date.now();
    try {
      const r = await ai.test(req.body?.model, controller.signal);
      log(`AI test ${r.model} -> ok (${Date.now() - started} ms)`);
      res.json({ ok: true, provider: r.provider, model: r.model });
    } catch (err) {
      log(`AI test -> ${err instanceof AiError ? err.code : 'error'} (${Date.now() - started} ms)`);
      sendError(res, err, 'The connection test failed.');
    }
  });

  router.delete('/notices', (_req, res) =>
    reply(res, () => {
      ai.dismissNotices();
      return { notices: [] };
    }),
  );

  // ---- Prompt Studio ----
  router.get('/prompts', (_req, res) => reply(res, () => prompts.list()));
  router.post('/prompts', (req, res) => reply(res, () => prompts.create(req.body), 201));
  router.post('/prompts/active', (req, res) => reply(res, () => prompts.setActive(req.body?.id)));
  router.post('/prompts/default', (req, res) => reply(res, () => prompts.setDefault(req.body?.id)));
  router.put('/prompts/:id', (req, res) => reply(res, () => prompts.update(req.params.id, req.body)));
  router.delete('/prompts/:id', (req, res) => reply(res, () => prompts.remove(req.params.id)));
  router.post('/prompts/:id/duplicate', (req, res) => reply(res, () => prompts.duplicate(req.params.id), 201));
  router.post('/prompts/:id/reset', (req, res) => reply(res, () => prompts.reset(req.params.id)));
  router.get('/prompts/:id/preview', (req, res) => reply(res, () => jobs.preview(req.params.id)));

  // ---- the manual media selection (one use) ----
  router.get('/selection', (_req, res) => reply(res, () => selection.get()));
  router.put('/selection', (req, res) => reply(res, () => selection.set(req.body?.keys)));
  router.delete('/selection', (_req, res) => reply(res, () => selection.clear()));

  // ---- jobs ----
  router.get('/jobs', (req, res) =>
    reply(res, () =>
      jobs.list({
        before: typeof req.query.before === 'string' ? req.query.before : undefined,
        limit: typeof req.query.limit === 'string' ? Number.parseInt(req.query.limit, 10) : undefined,
        promptId: typeof req.query.promptId === 'string' ? req.query.promptId : undefined,
        states: listParam(req.query.state, JOB_STATES),
        triggers: listParam(req.query.trigger, JOB_TRIGGERS),
        from: numberParam(req.query.from),
        to: numberParam(req.query.to),
      }),
    ),
  );
  router.get('/jobs/:id', (req, res) => {
    const job = jobs.get(req.params.id);
    if (!job) return void res.status(404).json(errorBody('NotFound', 'No such job.'));
    res.json(job);
  });
  router.post('/jobs', (req, res) => reply(res, () => jobs.createFromWebsite(req.body ?? {}), 202));
  router.post('/jobs/:id/cancel', (req, res) => reply(res, () => jobs.cancel(req.params.id)));
  router.post('/jobs/:id/rerun', (req, res) => reply(res, () => jobs.rerun(req.params.id, req.body ?? {}), 202));
  router.post('/jobs/:id/resend', (req, res) => replyAsync(res, () => jobs.resend(req.params.id), 'The answer could not be sent.'));

  return router;
}

/**
 * Cancels the request to Google when the browser goes away.
 * @param {import('express').Response} res
 */
function abortOnClose(res) {
  const controller = new AbortController();
  res.on('close', () => {
    if (!res.writableFinished) controller.abort();
  });
  return controller;
}
