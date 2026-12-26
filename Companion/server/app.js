// @ts-check
// The website's server: static files, the device gateway, the background
// event processor and the AI adapter.
//
//   /gateway/health                       the server answers (no auth)
//   /gateway/overview                     every connection layer's status (no secrets)
//   /gateway/pairing/restore              the remembered pairing, for this computer's browser
//   /gateway/state                        which VisionX the gateway talks to
//   /gateway/connect, disconnect          choose or drop it (localOrPaired)
//   /gateway/pair/request                 the glasses show their pairing code on the OLED
//   /gateway/background[/settings]        background operation (pairing code required)
//   /gateway/access                       URLs and QR code for phones (LAN mode)
//   /gateway/ca.crt                       the local CA certificate (HTTPS mode)
//   /device/api/*   forwarded to the device's HTTP API (allowlisted)
//   /device/ws      browsers attach to the gateway's one device connection
//   /ai/*           Google Gemini settings and statuses, Prompt Studio, selection, jobs
//   /library/*      the Mac media library (copies of the glasses' photos and videos)
//   everything else the built React app (npm start)

import express from 'express';
import { timingSafeEqual } from 'node:crypto';
import fs from 'node:fs';
import http from 'node:http';
import https from 'node:https';
import path from 'node:path';
import { accessInfo } from './access.js';
import { defaultCredentialStore, keychainAvailable, keychainStore } from './ai/credentials.js';
import { createGeminiProvider } from './ai/gemini.js';
import { aiRoutes } from './ai/routes.js';
import { AiService } from './ai/service.js';
import { JobManager } from './ai/jobs.js';
import { PromptStore } from './ai/prompts.js';
import { SelectionStore } from './ai/selection.js';
import { DEFAULT_PROMPT, StateStore } from './background/store.js';
import { MediaLibrary } from './library/library.js';
import { libraryRoutes } from './library/routes.js';
import { DEFAULT_DEVICE, DeviceGateway, NotVisionXError } from './device/gateway.js';
import { PairingStore } from './device/pairing.js';
import { deviceProxy } from './device/proxy.js';
import { DeviceSession, normalizeCode } from './device/session.js';
import { TargetError } from './device/target.js';
import { deviceRequest, readJson, UpstreamError } from './device/upstream.js';
import { attachDeviceSocketProxy } from './device/wsProxy.js';
import { errorBody, peerAllowed, requestGuard, securityHeaders } from './security.js';

const VERSION = (() => {
  try {
    return String(JSON.parse(fs.readFileSync(new URL('../package.json', import.meta.url), 'utf8')).version);
  } catch {
    return 'unknown';
  }
})();

/**
 * @param {import('./config.js').ServerConfig} config
 * @param {{
 *   ai?: { credentials?: import('./ai/credentials.js').CredentialStore, gemini?: import('./ai/gemini.js').GeminiProvider, baseUrl?: string, statusIntervalMs?: number, startChecks?: boolean },
 *   resolve?: (host: string) => Promise<string>,
 *   log?: (line: string) => void,
 *   tls?: { key: Buffer, cert: Buffer } | null,
 *   localNames?: () => Set<string>,
 *   sessionOptions?: { heartbeatMs?: number, silenceMs?: number, maxBackoffMs?: number, idleGraceMs?: number, statusPollMs?: number },
 *   restoreRetryMs?: number,
 *   library?: { freeBytes?: (dir: string) => number | null, backoffMs?: number[], reconcileMs?: number, fullReconcileMs?: number, startingRetryMs?: number, thumbnailer?: import('./media/thumbnail.js').Thumbnailer | null },
 *   pairing?: { keychain?: import('./ai/credentials.js').CredentialStore | null },
 *   peerAddress?: (req: import('node:http').IncomingMessage) => string | undefined,
 * }} [deps]  Tests inject a key store and a fake Gemini endpoint
 *   (`ai.baseUrl`, scripts/fake-gemini.mjs; never Google), a resolver and timings.
 *   `pairing.keychain`: where the pairing code is kept (null: the 0600 file;
 *   default: the macOS Keychain when available). `peerAddress`: the address
 *   the access checks use (default: the TCP peer); tests use it to act as a
 *   phone on the LAN.
 */
export function createServer(config, deps = {}) {
  const log = deps.log ?? ((line) => console.log(`[visionx] ${line}`));
  const ai = new AiService({
    stateDir: config.stateDir,
    credentials: deps.ai?.credentials ?? defaultCredentialStore({ stateDir: config.stateDir, prefer: config.credentialStore }),
    // Tests and the e2e run: a fake Gemini on 127.0.0.1 (scripts/fake-gemini.mjs), never Google.
    gemini: deps.ai?.gemini ?? createGeminiProvider({ baseUrl: deps.ai?.baseUrl ?? (config.testProviderUrl || undefined) }),
    statusIntervalMs: deps.ai?.statusIntervalMs,
    legacyEnvKey: config.legacyAnthropicKey,
    log,
  });
  const tls = deps.tls ?? null;
  const hostPolicy = { allowedHosts: config.allowedHosts, localNames: deps.localNames };
  const gateway = new DeviceGateway({
    allowLoopbackDevice: config.allowLoopbackDevice,
    deviceAllowlist: config.deviceAllowlist,
  });
  const store = new StateStore(config.stateDir);
  let settings = store.loadSettings();
  const pairing = new PairingStore({
    stateDir: config.stateDir,
    keychain:
      deps.pairing && 'keychain' in deps.pairing
        ? (deps.pairing.keychain ?? null)
        : config.credentialStore !== 'file' && keychainAvailable()
          ? keychainStore()
          : null,
    log,
  });
  const peerOf = deps.peerAddress ?? ((/** @type {import('node:http').IncomingMessage} */ req) => req.socket.remoteAddress);
  const session = new DeviceSession(gateway, { log, ...deps.sessionOptions });
  const startedAt = Date.now();
  const library = new MediaLibrary({
    root: config.libraryDir,
    session,
    log,
    minFreeBytes: config.libraryMinFreeBytes,
    freeBytes: deps.library?.freeBytes,
    backoffMs: deps.library?.backoffMs,
    reconcileMs: deps.library?.reconcileMs,
    fullReconcileMs: deps.library?.fullReconcileMs,
    startingRetryMs: deps.library?.startingRetryMs,
    thumbnailer: deps.library?.thumbnailer,
  });
  const prompts = new PromptStore({ stateDir: config.stateDir, legacyPrompt: store.legacyPrompt(), legacyDefault: DEFAULT_PROMPT });
  const selection = new SelectionStore({ stateDir: config.stateDir, exists: (key) => library.get(key) !== null });
  const jobs = new JobManager({ stateDir: config.stateDir, ai, prompts, selection, library, session, settings: () => settings, log });
  if (deps.ai?.startChecks !== false) ai.start();
  /** The last time the selected device answered (connect or live session). */
  let deviceCheck = /** @type {{ ok: boolean, at: number, error: string | null } | null} */ (null);
  session.on('live', () => (deviceCheck = { ok: true, at: Date.now(), error: null }));
  session.on('down', () => (deviceCheck = { ok: false, at: Date.now(), error: 'The event connection to the glasses dropped.' }));

  /** Background operation: the stored credential's device, or null. */
  let background = /** @type {{ device: string } | null} */ (null);
  const stopBackground = () => {
    background = null;
    restoreMismatch = null;
    void pairing.clear();
    session.setBackground(false);
  };
  /**
   * This computer (loopback), or a request carrying the glasses' pairing code
   * (the session's or the remembered one).
   * @param {import('express').Request} req
   */
  const trusted = async (req) => {
    if (peerAllowed(peerOf(req), false)) return true;
    const auth = req.headers.authorization ?? '';
    const token = /^Bearer [A-Za-z0-9-]{1,64}$/.test(auth) ? auth.slice(7) : '';
    if (!token) return false;
    if (session.codeMatches(token)) return true;
    await pairing.ready;
    const stored = pairing.current();
    return stored !== null && codeEquals(stored.code, token);
  };
  /**
   * localOrPaired (docs/V1_RELEASE_API.md): this computer, or the glasses'
   * pairing code. Loads started by another site's page are refused
   * (Sec-Fetch-Site), so a page elsewhere cannot embed the library.
   * @type {import('express').RequestHandler}
   */
  const localOrPaired = async (req, res, next) => {
    const site = req.headers['sec-fetch-site'];
    if (site !== undefined && site !== 'same-origin' && site !== 'none') {
      res.status(403).json(errorBody('CrossOrigin', 'Requests from other websites are refused.'));
      return;
    }
    if (await trusted(req)) return next();
    res.status(401).json(errorBody('Unauthorized', 'Enter the pairing code of the glasses to do this from this device.'));
  };
  /** Set when a remembered pairing was not used because other glasses answered. */
  let restoreMismatch = /** @type {{ expected: string, found: string | null, at: number } | null} */ (null);
  /** The glasses at the selected address are not the remembered ones. */
  const identityMismatch = (/** @type {{ deviceId: string | null } | null} */ cred) =>
    cred !== null && cred.deviceId !== null && gateway.info !== null && gateway.info.deviceId !== cred.deviceId;
  // A pairing remembered without a deviceId (made with 1.x firmware) gets the
  // deviceId of the glasses that accepted the code.
  session.on('live', () => {
    const cred = pairing.current();
    const deviceId = gateway.info?.deviceId ?? null;
    if (background && cred && cred.deviceId === null && deviceId && session.codeMatches(cred.code)) void pairing.save({ ...cred, deviceId });
  });

  session.on('authFailed', () => {
    if (background) log('background operation stopped: the pairing code was refused');
    stopBackground();
  });

  const app = express();
  app.disable('x-powered-by');
  app.set('etag', false);
  app.use(requestGuard(hostPolicy));
  app.use(securityHeaders);

  // ---- gateway --------------------------------------------------------------
  const gatewayRouter = express.Router();
  gatewayRouter.use(express.json({ limit: '4kb' }));
  gatewayRouter.use((_req, res, next) => {
    res.setHeader('Cache-Control', 'no-store');
    next();
  });

  gatewayRouter.get('/state', async (_req, res) => {
    await pairing.ready;
    res.json({
      device: gateway.target ? { host: gateway.target.label, address: gateway.target.address } : null,
      info: gateway.info,
      defaultDevice: config.defaultDevice || DEFAULT_DEVICE,
      events: { state: session.state, paired: session.hasCode(), wrongDevice: session.wrongDevice },
      background: { enabled: background !== null },
      remembered: pairing.current() !== null,
    });
  });

  gatewayRouter.get('/health', (_req, res) => {
    res.json({ ok: true, version: VERSION, startedAt, uptimeMs: Date.now() - startedAt });
  });

  // No auth: a phone on the LAN may see the layers. Without the pairing code
  // it does not get answer text or the glasses' cached status.
  gatewayRouter.get('/overview', async (req, res) => {
    const isTrusted = await trusted(req);
    const aiStatus = await ai.status();
    const active = aiStatus.providers[0];
    const lib = library.status();
    const js = jobs.status();
    const s = session.status();
    const info = gateway.info;
    const cache = session.statusCache;
    /** @template {{ answerPreview?: string | null, summary?: string | null } | null} J @param {J} j @returns {J} */
    const redact = (j) => (j && !isTrusted ? { ...j, answerPreview: null, summary: null } : j);
    res.json({
      serverTime: Date.now(),
      gateway: { ok: true, version: VERSION, access: config.access, https: tls !== null },
      device: {
        selected: gateway.target !== null,
        host: gateway.target?.label ?? null,
        address: gateway.target?.address ?? null,
        firmware: info?.firmware ?? null,
        reachable: gateway.target === null ? null : session.state === 'live' ? true : session.state === 'retrying' ? false : deviceCheck?.ok ?? null,
        lastCheckedAt: deviceCheck?.at ?? null,
        error: session.state === 'retrying' || session.state === 'wrongDevice' ? s.lastError : deviceCheck?.ok === false ? deviceCheck.error : null,
        apiVersion: info?.apiVersion ?? null,
        protocol: info?.mode ?? null,
        warning: info?.warning ?? null,
        deviceId: info?.deviceId ?? null,
        cardId: info?.cardId ?? null,
        bootId: info?.bootId ?? null,
        displayWindowPages: info?.displayWindowPages ?? null,
        features: info?.features ?? [],
        time: info?.time ?? null,
        wrongDevice: s.wrongDevice ?? restoreMismatch,
        recording: s.recording,
        // The glasses' GET /api/status, polled by the gateway every 10 s while live.
        status: isTrusted && cache ? { at: cache.at, ageMs: Date.now() - cache.at, live: session.state === 'live', ...cache.data } : null,
      },
      deviceAuth: {
        state: s.state,
        paired: s.paired,
        remembered: pairing.current() !== null,
        background: background !== null,
        lastLiveAt: s.lastLiveAt,
        lastError: s.lastError,
        reconnects: s.reconnects,
      },
      library: {
        photos: lib.photos,
        videos: lib.videos,
        pending: lib.pending,
        failed: lib.failed,
        damaged: lib.damaged,
        syncing: lib.syncing,
        lastSyncAt: lib.lastSyncAt,
        lastError: lib.lastError,
        freeBytes: lib.freeBytes,
        lowSpace: lib.lowSpace,
        lastSuccessAt: lib.lastSuccessAt,
        mode: lib.mode,
        warning: lib.warning,
        paused: lib.paused,
        queue: lib.queue,
        transfer: lib.transfer,
      },
      ai: {
        provider: aiStatus.provider,
        providerLabel: aiStatus.providerLabel,
        model: aiStatus.model,
        configured: aiStatus.configured,
        keyError: active.keyError,
        test: active.test,
        lastJob: redact(js.lastJob),
        notices: aiStatus.notices,
        // Separate layers: the internet, Gemini answering, the key, the current job.
        statuses: { ...aiStatus.statuses, job: redact(js.running) },
        media: aiStatus.media,
        timeouts: aiStatus.timeouts,
      },
      jobs: { running: redact(js.running), waiting: js.waiting },
    });
  });

  // This computer's browser gets the remembered pairing code back, so a
  // reload or a restart does not ask for it again. Loopback only, and the
  // CSRF header (requestGuard) keeps other sites' pages out.
  gatewayRouter.post('/pairing/restore', async (req, res) => {
    if (!peerAllowed(peerOf(req), false)) {
      res.status(403).json(errorBody('LocalOnly', 'The remembered pairing is only available on the computer running the website’s server.'));
      return;
    }
    await pairing.ready;
    const credential = pairing.current();
    if (!credential) return void res.json({ remembered: false });
    let reachable = true;
    if (!gateway.target) {
      try {
        await gateway.connect(credential.device, deps.resolve);
        deviceCheck = { ok: true, at: Date.now(), error: null };
      } catch (err) {
        reachable = false;
        deviceCheck = { ok: false, at: Date.now(), error: err instanceof Error ? err.message : 'unreachable' };
      }
    } else if (gateway.target.label !== credential.device) {
      return void res.json({ remembered: false });
    }
    if (reachable && identityMismatch(credential)) {
      // Other glasses answer at the remembered address: the code stays here.
      restoreMismatch = { expected: /** @type {string} */ (credential.deviceId), found: gateway.info?.deviceId ?? null, at: Date.now() };
      return void res.json({ remembered: true, device: credential.device, reachable: true, wrongDevice: true });
    }
    restoreMismatch = null;
    if (reachable && !background) {
      background = { device: credential.device };
      session.setCode(credential.code, credential.deviceId ?? gateway.info?.deviceId ?? null);
      session.setBackground(true);
    }
    res.json({ remembered: true, device: credential.device, code: credential.code, reachable });
  });

  /** @param {import('express').Response} res @param {unknown} err */
  const connectError = (res, err) => {
    if (err instanceof TargetError) {
      res.status(400).json(errorBody(err.code, err.message));
    } else if (err instanceof NotVisionXError) {
      res.status(502).json(errorBody(err.code, err.message));
    } else if (err instanceof UpstreamError) {
      res.status(err.code === 'DeviceTimeout' ? 504 : 502).json(errorBody(err.code, err.message));
    } else {
      res.status(500).json(errorBody('ConnectFailed', 'Connecting failed.'));
    }
  };

  // Which glasses the gateway uses: this computer, or a device with the code.
  // Without a host, the default (VISIONX_DEVICE or visionx.local).
  gatewayRouter.post('/connect', localOrPaired, async (req, res) => {
    const host = typeof req.body?.host === 'string' && req.body.host.trim() ? req.body.host : config.defaultDevice || DEFAULT_DEVICE;
    try {
      const { target, info } = await gateway.connect(host, deps.resolve);
      log(`connected to ${target.label} (${target.address})`);
      deviceCheck = { ok: true, at: Date.now(), error: null };
      if (background && background.device !== target.label) {
        const cred = pairing.current();
        if (cred?.deviceId && info.deviceId === cred.deviceId) {
          // The same glasses under another address (IP <-> visionx.local): keep the pairing.
          await pairing.save({ ...cred, device: target.label });
          background = { device: target.label };
          session.setCode(cred.code, cred.deviceId);
          session.setBackground(true);
          log(`background operation continues for the same glasses at ${target.label}`);
        } else {
          stopBackground(); // another device
        }
      }
      res.json({ device: { host: target.label, address: target.address }, info });
    } catch (err) {
      connectError(res, err);
    }
  });

  /**
   * First pairing: the glasses show their pairing code on the OLED for 60 s
   * (POST /api/pair/show; the code never travels over the network). This
   * computer may also choose the glasses here (`host`, default
   * visionx.local); another device may only ask the selected glasses.
   */
  gatewayRouter.post('/pair/request', async (req, res) => {
    const host = typeof req.body?.host === 'string' ? req.body.host.trim() : '';
    if (!gateway.target || (host && host !== gateway.target.label)) {
      if (!(await trusted(req))) {
        res.status(401).json(errorBody('Unauthorized', 'Choose the glasses on the computer running the website’s server first.'));
        return;
      }
      try {
        const { target } = await gateway.connect(host || config.defaultDevice || DEFAULT_DEVICE, deps.resolve);
        log(`connected to ${target.label} (${target.address})`);
        deviceCheck = { ok: true, at: Date.now(), error: null };
      } catch (err) {
        return void connectError(res, err);
      }
    }
    const target = /** @type {import('./device/target.js').DeviceTarget} */ (gateway.target);
    const device = { host: target.label, address: target.address };
    const notSupported = () =>
      res.status(501).json(errorBody('NotSupported', `These glasses (firmware ${gateway.info?.firmware ?? 'unknown'}) cannot show the code on request. Read it with \`auth show\` on the USB console.`));
    if ((gateway.info?.apiVersion ?? 0) < 2) return void notSupported(); // POST /api/pair/show is protocol v2
    try {
      const up = await deviceRequest({ target, method: 'POST', path: '/api/pair/show', body: Buffer.alloc(0), timeoutMs: 8000 });
      /** @type {any} */
      const body = await readJson(up).catch(() => null);
      if (up.statusCode === 202) {
        log(`pairing: the glasses at ${target.label} show their code`);
        return void res.status(202).json({ shown: true, shownForMs: Number(body?.shownForMs) || 60_000, device, info: gateway.info });
      }
      if (up.statusCode === 409) return void res.status(409).json(errorBody('DeviceBusy', 'The glasses are recording. Stop the recording, then ask for the code again.'));
      if (up.statusCode === 503) return void res.status(503).json(errorBody('NotPaired', 'The glasses have no pairing code yet. Restart them: the code is created when their web server starts.'));
      if (up.statusCode === 429) {
        const after = Number.parseInt(String(up.headers['retry-after'] ?? ''), 10) || 15;
        res.setHeader('Retry-After', String(after));
        return void res.status(429).json(errorBody('TooSoon', `The code was shown moments ago. Look at the glasses, or ask again in ${after} s.`, { retryAfterS: after }));
      }
      if (up.statusCode === 404 || up.statusCode === 405 || up.statusCode === 401) return void notSupported();
      res.status(502).json(errorBody('DeviceError', `The glasses answered HTTP ${up.statusCode}.`));
    } catch (err) {
      connectError(res, err);
    }
  });

  // Disconnect also ends background operation and forgets the stored code.
  gatewayRouter.post('/disconnect', localOrPaired, (_req, res) => {
    stopBackground();
    gateway.disconnect();
    res.json({ ok: true });
  });

  gatewayRouter.get('/access', async (_req, res) => {
    res.json(await accessInfo(config, tls !== null));
  });

  gatewayRouter.get('/ca.crt', (_req, res) => {
    const file = path.join(config.certDir, 'ca.crt');
    if (tls === null || !fs.existsSync(file)) {
      res.status(404).json(errorBody('NotFound', 'HTTPS is not set up (npm run cert, VISIONX_HTTPS=1).'));
      return;
    }
    res.setHeader('Content-Type', 'application/x-x509-ca-cert');
    res.setHeader('Content-Disposition', 'attachment; filename="VisionX-Companion-CA.crt"');
    res.send(fs.readFileSync(file));
  });

  /**
   * The background routes carry the device's pairing code (Bearer): they
   * show AI answers and change what the gateway does with the glasses.
   * @param {import('express').Request} req @param {import('express').Response} res
   */
  async function requirePairing(req, res) {
    if (!gateway.target) {
      res.status(409).json(errorBody('NotConnected', 'No VisionX is selected. Connect to the glasses first.'));
      return null;
    }
    const auth = req.headers.authorization ?? '';
    const token = /^Bearer [A-Za-z0-9-]{1,64}$/.test(auth) ? auth.slice(7) : '';
    if (token && session.codeMatches(token)) return token;
    const verdict = token ? await session.verifyCode(token) : 'invalid';
    if (verdict === 'ok') return token;
    if (verdict === 'locked') res.status(429).json(errorBody('TooManyAttempts', 'Too many wrong pairing codes. Try again later.'));
    else if (verdict === 'unreachable') res.status(502).json(errorBody('DeviceUnreachable', 'The glasses cannot be reached to check the pairing code.'));
    else res.status(401).json(errorBody('Unauthorized', 'The pairing code was not accepted.'));
    return null;
  }

  const backgroundState = async () => {
    const aiConfigured = await ai.isConfigured();
    return {
      serverTime: Date.now(),
      background: { enabled: background !== null, device: background?.device ?? null },
      gateway: { access: config.access, https: tls !== null, uptimeMs: Math.round(process.uptime() * 1000) },
      events: session.status(),
      processor: { ...jobs.status(), enabled: settings.autoAnswer, aiConfigured },
      library: library.status(),
      // The active Prompt Studio prompt is the one the encoder uses.
      settings: { ...settings, activePromptId: prompts.active().id, activePromptName: prompts.active().name },
      ai: { ...ai.selection(), configured: aiConfigured },
    };
  };

  gatewayRouter.get('/background', async (req, res) => {
    if ((await requirePairing(req, res)) === null) return;
    res.json(await backgroundState());
  });

  gatewayRouter.post('/background', async (req, res) => {
    const token = await requirePairing(req, res);
    if (token === null || !gateway.target) return;
    if (req.body?.enabled === true) {
      const deviceId = gateway.info?.deviceId ?? null;
      await pairing.save({ device: gateway.target.label, code: normalizeCode(token), deviceId });
      background = { device: gateway.target.label };
      session.setCode(token, deviceId);
      session.setBackground(true);
      log(`background operation on for ${gateway.target.label}`);
    } else if (req.body?.enabled === false) {
      stopBackground();
      log('background operation off');
    } else {
      res.status(400).json(errorBody('InvalidArgument', '{"enabled": true|false} is expected.'));
      return;
    }
    res.json(await backgroundState());
  });

  gatewayRouter.post('/background/settings', async (req, res) => {
    if ((await requirePairing(req, res)) === null) return;
    const b = req.body ?? {};
    const next = { ...settings };
    if (b.autoAnswer !== undefined) {
      if (typeof b.autoAnswer !== 'boolean') return void res.status(400).json(errorBody('InvalidArgument', 'autoAnswer must be true or false.'));
      next.autoAnswer = b.autoAnswer;
    }
    if (b.prompt !== undefined) {
      // 1.0 set the glasses' prompt here; prompts live in Prompt Studio now.
      return void res.status(400).json(errorBody('InvalidArgument', 'The prompt is no longer set here: edit and activate prompts in Prompt Studio (/ai/prompts).'));
    }
    if (b.displayMs !== undefined) {
      if (!Number.isInteger(b.displayMs) || b.displayMs < 0 || b.displayMs > 600_000) {
        return void res.status(400).json(errorBody('InvalidArgument', 'displayMs must be 0–600000.'));
      }
      next.displayMs = b.displayMs;
    }
    settings = next;
    store.saveSettings(settings);
    res.json(await backgroundState());
  });

  app.use('/gateway', gatewayRouter);
  app.use('/device', deviceProxy(gateway, log, { blocked: () => (session.wrongDevice ? session.lastError : null) }));
  app.use('/ai', aiRoutes({ ai, log, prompts, jobs, selection, access: localOrPaired, isLocal: (req) => peerAllowed(peerOf(req), false) }));
  app.use('/library', libraryRoutes({ library, access: localOrPaired }));

  // Unknown API paths get JSON, not the app's index.html.
  app.use(['/gateway', '/device', '/ai', '/library'], (_req, res) => {
    res.status(404).json(errorBody('NotFound', 'No such endpoint.'));
  });

  // ---- built frontend -----------------------------------------------------
  if (config.staticDir) {
    const root = path.resolve(config.staticDir);
    app.use(
      express.static(root, {
        index: false,
        setHeaders(res, file) {
          if (file.includes(`${path.sep}assets${path.sep}`)) {
            res.setHeader('Cache-Control', 'public, max-age=31536000, immutable');
          } else {
            res.setHeader('Cache-Control', 'no-cache');
          }
        },
      }),
    );
    app.get(/.*/, (_req, res) => {
      res.setHeader('Cache-Control', 'no-cache');
      res.sendFile(path.join(root, 'index.html'));
    });
  }

  // Body-parser and other errors: the error envelope, never a stack trace.
  /** @type {import('express').ErrorRequestHandler} */
  const onError = (err, _req, res, _next) => {
    const status = typeof err?.status === 'number' ? err.status : 500;
    const code = status === 413 ? 'PayloadTooLarge' : status === 400 ? 'InvalidArgument' : 'ServerError';
    const message =
      status === 413 ? 'The request is too large.' : status === 400 ? 'The request body is not valid JSON.' : 'Server error.';
    if (status >= 500) log(`error: ${err?.message ?? err}`);
    res.status(status).json(errorBody(code, message));
  };
  app.use(onError);

  // ---- listeners --------------------------------------------------------------
  const server = http.createServer(app);
  /** @type {import('node:http').Server[]} */
  const servers = [server];
  /** @type {import('node:https').Server | null} */
  let secureServer = null;
  if (tls) {
    secureServer = https.createServer({ key: tls.key, cert: tls.cert }, app);
    servers.push(secureServer);
  }
  // LAN mode listens on every interface: drop peers outside private networks
  // before any HTTP is parsed.
  for (const s of servers) {
    s.on('connection', (socket) => {
      if (!peerAllowed(socket.remoteAddress, config.access === 'lan')) socket.destroy();
    });
  }
  const sockets = attachDeviceSocketProxy(servers, gateway, session, { hostPolicy, log });

  /** @type {NodeJS.Timeout | null} */
  let restoreTimer = null;
  /**
   * Background operation after a restart (e.g. at login): connect to the
   * stored device and resume, retrying while the glasses are unreachable.
   */
  async function restoreBackground() {
    await pairing.ready;
    const credential = pairing.current();
    if (!credential) return false;
    try {
      await gateway.connect(credential.device || DEFAULT_DEVICE, deps.resolve);
    } catch (err) {
      log(`background: ${credential.device} not reachable yet (${err instanceof Error ? err.message : 'error'}); retrying`);
      restoreTimer = setTimeout(() => void restoreBackground(), deps.restoreRetryMs ?? 30_000);
      return false;
    }
    if (identityMismatch(credential)) {
      // Never send the remembered code to other glasses at the same address.
      restoreMismatch = { expected: /** @type {string} */ (credential.deviceId), found: gateway.info?.deviceId ?? null, at: Date.now() };
      log(`background: different glasses answer at ${credential.device}; the pairing code was not sent; retrying`);
      restoreTimer = setTimeout(() => void restoreBackground(), deps.restoreRetryMs ?? 30_000);
      return false;
    }
    restoreMismatch = null;
    background = { device: credential.device };
    session.setCode(credential.code, credential.deviceId ?? gateway.info?.deviceId ?? null);
    session.setBackground(true);
    log(`background operation resumed for ${credential.device}`);
    return true;
  }

  function close() {
    if (restoreTimer) clearTimeout(restoreTimer);
    jobs.stop();
    ai.stop();
    library.stop();
    session.stop(4410, 'Server stopping');
    sockets.close();
  }
  server.on('close', close);

  return { app, server, secureServer, servers, gateway, session, library, prompts, jobs, selection, store, pairing, ai, restoreBackground, close };
}

/** Constant-time comparison of two pairing codes (dashes and case ignored). @param {string} a @param {string} b */
function codeEquals(a, b) {
  const x = Buffer.from(normalizeCode(a));
  const y = Buffer.from(normalizeCode(b));
  return x.length === y.length && timingSafeEqual(x, y);
}
