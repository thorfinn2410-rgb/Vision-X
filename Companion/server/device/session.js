// @ts-check
// The gateway's own connection to the glasses.
//
// One authenticated WebSocket to the device's /ws, kept by the gateway, not
// by a browser. The firmware accepts at most 4 WebSocket clients; every
// browser tab and phone attaches to this one connection instead of opening
// its own. Device events are fanned out to the attached browsers and handed
// to the background processor.
//
// The pairing code is held in memory while the session is needed: while a
// browser is attached, or while background operation is enabled (then it is
// also stored on disk by store.js). It is never logged.
//
// Before every connection attempt the session re-resolves the address (a
// new DHCP lease, visionx.local) and asks GET /api/info (public). When the
// pairing is bound to a deviceId and the glasses at that address report
// another one, the code is NOT sent: the state becomes 'wrongDevice' and the
// session keeps checking with back-off until the right glasses answer.
//
// While live the session polls GET /api/status every 10 s (skipped while
// another gateway request to the glasses is in flight) and keeps the result
// as the status cache shown in /gateway/overview. VIDEO_STARTED and
// VIDEO_COMPLETE/VIDEO_FAILED (and the cached status) set `recording`, which
// pauses media downloads (the glasses' main loop serves them).
//
// Lifecycle: connect → send {"type":"auth","token"} → DEVICE_CONNECTED (live)
// → heartbeat "ping" every 15 s, replaced after 25 s of silence → on loss,
// reconnect with back-off (1 s doubling to 30 s, ±20 % jitter). AUTH_FAILED
// (the code was replaced with `auth new`) stops the session and forgets the
// code, so a stale code never runs into the device's lockout.
//
// Events are not a durable history: the firmware drops them while no client
// is connected. After every reconnect the session emits 'live' with
// reconnected = true, so listeners re-read the device state.

import { EventEmitter } from 'node:events';
import { timingSafeEqual } from 'node:crypto';
import { WebSocket } from 'ws';
import { deviceRequest, readBody, UpstreamError } from './upstream.js';

/** Close codes the browser sees (4000–4999 are application-defined). */
export const CLOSE = {
  notConnected: 4409, // no VisionX selected in the gateway
  unreachable: 4502, // the device socket could not be opened
  deviceClosed: 4500, // the device connection dropped
  gatewayDisconnected: 4410, // the user disconnected the gateway
  authFailed: 4401, // the pairing code was refused
  wrongDevice: 4403, // other glasses answer at the paired address
};

/** @param {string} code */
export function normalizeCode(code) {
  return String(code ?? '').replace(/[\s-]/g, '').toUpperCase();
}

const CODE_FORMAT = /^[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{24}$/;

/**
 * @typedef {'idle' | 'connecting' | 'authenticating' | 'live' | 'retrying' | 'authFailed' | 'wrongDevice'} SessionState
 * @typedef {{ send(text: string): void, close(code?: number, reason?: string): void, readyState: number }} BrowserSocket
 */

export class DeviceSession extends EventEmitter {
  /**
   * @param {import('./gateway.js').DeviceGateway} gateway
   * @param {{ log: (line: string) => void, heartbeatMs?: number, silenceMs?: number,
   *   maxBackoffMs?: number, idleGraceMs?: number, random?: () => number, statusPollMs?: number }} options
   */
  constructor(gateway, options) {
    super();
    this.gateway = gateway;
    this.log = options.log;
    this.heartbeatMs = options.heartbeatMs ?? 15_000;
    this.silenceMs = options.silenceMs ?? 25_000;
    this.maxBackoffMs = options.maxBackoffMs ?? 30_000;
    this.idleGraceMs = options.idleGraceMs ?? 10_000;
    this.random = options.random ?? Math.random;
    this.statusPollMs = options.statusPollMs ?? 10_000;
    /** @type {string | null} */
    this.code = null;
    /** @type {string | null} the deviceId the code belongs to (null: not known yet) */
    this.boundDeviceId = null;
    /** @type {{ expected: string, found: string | null, at: number } | null} */
    this.wrongDevice = null;
    this.connecting = false;
    this.connectSeq = 0;
    /** gateway requests to the glasses in flight (fetches and open download streams) */
    this.inflight = 0;
    this.polling = false;
    /** @type {{ at: number, data: StatusSnapshot } | null} */
    this.statusCache = null;
    /** @type {NodeJS.Timeout | null} */ this.statusTimer = null;
    this.recording = false;
    this.background = false;
    /** @type {Set<BrowserSocket>} */
    this.browsers = new Set();
    /** @type {WebSocket | null} */
    this.ws = null;
    /** @type {SessionState} */
    this.state = 'idle';
    this.stateSince = Date.now();
    this.attempts = 0;
    this.everLive = false;
    this.reconnects = 0;
    /** @type {string | null} */
    this.hello = null;
    /** @type {string | null} */
    this.lastError = null;
    this.lastEventAt = 0;
    this.lastLiveAt = 0;
    /** @type {string[]} recent raw messages, for duplicate detection */
    this.recent = [];
    /** @type {Array<{ at: number, event: string }>} */
    this.history = [];
    /** @type {NodeJS.Timeout | null} */ this.retryTimer = null;
    /** @type {NodeJS.Timeout | null} */ this.authTimer = null;
    /** @type {NodeJS.Timeout | null} */ this.heartbeat = null;
    /** @type {NodeJS.Timeout | null} */ this.idleTimer = null;
    this.lastMessageAt = 0;

    gateway.onDisconnect(() => this.stop(CLOSE.gatewayDisconnected, 'Disconnected'));
  }

  // ---- pairing code ------------------------------------------------------

  hasCode() {
    return this.code !== null;
  }

  /** @param {string} token */
  codeMatches(token) {
    if (this.code === null) return false;
    const a = Buffer.from(normalizeCode(token));
    const b = Buffer.from(this.code);
    return a.length === b.length && timingSafeEqual(a, b);
  }

  /**
   * Asks the device whether `token` is its pairing code (GET /api/status).
   * The device counts wrong codes towards its lockout, as for any request.
   * @param {string} token
   * @returns {Promise<'ok' | 'invalid' | 'locked' | 'unreachable' | 'notConnected'>}
   */
  async verifyCode(token) {
    const target = this.gateway.target;
    if (!target) return 'notConnected';
    const code = normalizeCode(token);
    if (!CODE_FORMAT.test(code)) return 'invalid';
    try {
      const res = await deviceRequest({
        target,
        method: 'GET',
        path: '/api/status',
        headers: { Authorization: `Bearer ${code}` },
        timeoutMs: 8000,
      });
      res.resume();
      if (res.statusCode === 200) return 'ok';
      if (res.statusCode === 429) return 'locked';
      if (res.statusCode === 401 || res.statusCode === 503) return 'invalid';
      return 'unreachable';
    } catch {
      return 'unreachable';
    }
  }

  /**
   * Uses this (verified) code from now on; reconnects if it changed.
   * @param {string} token
   * @param {string | null} [deviceId]  the glasses the code belongs to (default: the selected glasses' deviceId)
   */
  setCode(token, deviceId) {
    const code = normalizeCode(token);
    const bound = deviceId !== undefined ? deviceId : (this.gateway.info?.deviceId ?? null);
    if (this.code === code) {
      if (bound && !this.boundDeviceId) this.boundDeviceId = bound;
      this.ensureRunning();
      return;
    }
    const restart = this.ws !== null || this.connecting;
    this.code = code;
    this.boundDeviceId = bound;
    this.wrongDevice = null;
    if (this.state === 'authFailed') this.setState('idle');
    if (restart) this.closeUpstream();
    this.ensureRunning();
  }

  /** @param {boolean} on */
  setBackground(on) {
    this.background = on;
    if (on) this.ensureRunning();
    else this.maybeIdle();
  }

  // ---- browsers -------------------------------------------------------------

  /** @param {BrowserSocket} socket */
  attach(socket) {
    if (this.idleTimer) {
      clearTimeout(this.idleTimer);
      this.idleTimer = null;
    }
    this.browsers.add(socket);
    if (this.state === 'live' && this.hello) socket.send(this.hello);
    this.ensureRunning();
  }

  /** @param {BrowserSocket} socket */
  detach(socket) {
    this.browsers.delete(socket);
    this.maybeIdle();
  }

  // ---- device requests with the session's code -------------------------------

  /**
   * An HTTP request to the device with the session's pairing code.
   * @param {{ method: 'GET' | 'POST', path: string, json?: unknown, timeoutMs?: number, maxBytes?: number }} req
   * @returns {Promise<{ status: number, contentType: string, body: Buffer }>}
   */
  async deviceFetch(req) {
    const target = this.gateway.target;
    if (!target || !this.code) throw new UpstreamError('DeviceUnreachable', 'No paired VisionX.');
    if (this.wrongDevice) throw new UpstreamError('WrongDevice', 'Different glasses answer at this address; the pairing code is not sent to them.');
    /** @type {Record<string, string>} */
    const headers = { Authorization: `Bearer ${this.code}` };
    /** @type {Buffer | undefined} */
    let body;
    if (req.json !== undefined) {
      headers['Content-Type'] = 'application/json';
      body = Buffer.from(JSON.stringify(req.json));
    } else if (req.method === 'POST') {
      body = Buffer.alloc(0);
    }
    this.inflight += 1;
    try {
      const res = await deviceRequest({ target, method: req.method, path: req.path, headers, body, timeoutMs: req.timeoutMs ?? 8000 });
      const data = await readBody(res, req.maxBytes ?? 65536);
      return { status: res.statusCode ?? 0, contentType: String(res.headers['content-type'] ?? ''), body: data };
    } finally {
      this.inflight -= 1;
    }
  }

  /**
   * A GET to the device with the session's pairing code, returning the
   * response stream (for large files: photos and videos are written to disk
   * as they arrive). The caller consumes or destroys `res`.
   * @param {{ path: string, timeoutMs?: number, headers?: Record<string, string> }} req
   */
  async deviceStream(req) {
    const target = this.gateway.target;
    if (!target || !this.code) throw new UpstreamError('DeviceUnreachable', 'No paired VisionX.');
    if (this.wrongDevice) throw new UpstreamError('WrongDevice', 'Different glasses answer at this address; the pairing code is not sent to them.');
    this.inflight += 1;
    let res;
    try {
      res = await deviceRequest({ target, method: 'GET', path: req.path, headers: { ...(req.headers ?? {}), Authorization: `Bearer ${this.code}` }, timeoutMs: req.timeoutMs ?? 15_000 });
    } catch (err) {
      this.inflight -= 1;
      throw err;
    }
    let done = false;
    const release = () => {
      if (!done) this.inflight -= 1;
      done = true;
    };
    res.once('close', release);
    res.once('error', release);
    return res;
  }

  /** The device host the session talks to, or null. */
  deviceLabel() {
    return this.gateway.target?.label ?? null;
  }

  // ---- upstream connection ------------------------------------------------------

  shouldRun() {
    return this.code !== null && this.gateway.target !== null && (this.background || this.browsers.size > 0);
  }

  ensureRunning() {
    if (this.ws || this.connecting || this.retryTimer || !this.shouldRun() || this.state === 'authFailed') return;
    this.connect();
  }

  maybeIdle() {
    if (this.background || this.browsers.size > 0 || this.idleTimer) return;
    // A page reload detaches and re-attaches within a second: keep the
    // connection briefly instead of re-authenticating each time.
    this.idleTimer = setTimeout(() => {
      this.idleTimer = null;
      if (!this.background && this.browsers.size === 0) this.stop(CLOSE.deviceClosed, 'Idle');
    }, this.idleGraceMs);
  }

  /** One connection attempt: re-resolve, check the glasses' identity, then open the socket. */
  connect() {
    if (this.connecting || !this.gateway.target || !this.code) return;
    this.connecting = true;
    const seq = ++this.connectSeq;
    this.setState('connecting');
    void this.preflight().then((verdict) => {
      if (seq !== this.connectSeq) return; // stopped or restarted meanwhile
      this.connecting = false;
      if (!this.shouldRun() || this.state === 'authFailed') {
        if (!this.ws && !this.retryTimer && this.state !== 'authFailed') this.setState('idle');
        return;
      }
      if (verdict === 'ok') this.openSocket();
      else this.scheduleRetry(verdict === 'wrongDevice' ? 'wrongDevice' : 'retrying');
    });
  }

  /**
   * Re-resolves the address and asks GET /api/info (no pairing code).
   * @returns {Promise<'ok' | 'unreachable' | 'wrongDevice'>}
   */
  async preflight() {
    await this.gateway.refreshAddress();
    /** @type {import('./gateway.js').DeviceInfo} */
    let info;
    try {
      info = await this.gateway.refreshInfo();
    } catch (err) {
      this.lastError = err instanceof Error && err.message ? err.message : 'The glasses cannot be reached.';
      return 'unreachable';
    }
    const label = this.gateway.target?.label ?? 'this address';
    if (this.boundDeviceId && info.deviceId !== this.boundDeviceId) {
      const first = !this.wrongDevice;
      this.wrongDevice = { expected: this.boundDeviceId, found: info.deviceId, at: Date.now() };
      this.lastError = `Different glasses answer at ${label} (${info.deviceId ? `deviceId ${info.deviceId}` : 'no deviceId reported'}; paired: ${this.boundDeviceId}). The pairing code was not sent to them.`;
      if (first) {
        this.log(`device events: different glasses at ${label}; the pairing code was not sent`);
        this.emit('wrongDevice', this.wrongDevice);
      }
      for (const b of this.browsers) b.close(CLOSE.wrongDevice, 'Different glasses found');
      this.browsers.clear();
      return 'wrongDevice';
    }
    if (this.wrongDevice) this.log(`device events: the paired glasses answer at ${label} again`);
    this.wrongDevice = null;
    if (!this.boundDeviceId && info.deviceId) {
      this.boundDeviceId = info.deviceId;
      this.emit('deviceId', info.deviceId);
    }
    return 'ok';
  }

  openSocket() {
    const target = this.gateway.target;
    if (!target || !this.code) return;
    // No Origin header: the firmware accepts non-browser clients.
    const ws = new WebSocket(`ws://${target.address}:${target.port}/ws`, {
      handshakeTimeout: 5000,
      perMessageDeflate: false,
      maxPayload: 8192,
    });
    this.ws = ws;
    let opened = false;
    ws.on('open', () => {
      if (this.ws !== ws) return;
      opened = true;
      this.setState('authenticating');
      ws.send(JSON.stringify({ type: 'auth', token: this.code }));
      this.authTimer = setTimeout(() => {
        if (this.state !== 'live') ws.terminate();
      }, 6000);
    });
    ws.on('message', (data, isBinary) => {
      if (this.ws !== ws || isBinary) return;
      this.onMessage(data.toString());
    });
    ws.on('error', (err) => {
      if (this.ws === ws) this.lastError = describe(err);
    });
    ws.on('close', () => {
      if (this.ws !== ws) return;
      this.ws = null;
      this.clearTimers();
      const wasLive = this.state === 'live';
      if (this.state === 'authFailed') return;
      for (const b of this.browsers) {
        b.close(opened ? CLOSE.deviceClosed : CLOSE.unreachable, opened ? 'The glasses closed the event connection' : 'The glasses cannot be reached');
      }
      this.browsers.clear();
      this.stopStatusPoll();
      if (wasLive) {
        this.log('device events: connection lost');
        this.emit('down');
      }
      if (this.shouldRun()) this.scheduleRetry();
      else this.setState('idle');
    });
  }

  /** @param {string} text */
  onMessage(text) {
    this.lastMessageAt = Date.now();
    /** @type {any} */
    let msg;
    try {
      msg = JSON.parse(text);
    } catch {
      return;
    }
    if (!msg || typeof msg.event !== 'string') return;
    switch (msg.event) {
      case 'PONG':
        return;
      case 'AUTH_FAILED':
        this.log('device events: pairing code refused; forgetting it');
        this.lastError = 'The glasses no longer accept the stored pairing code (it may have been replaced with `auth new`). Pair again in the website.';
        this.code = null;
        this.boundDeviceId = null;
        this.setState('authFailed');
        for (const b of this.browsers) {
          b.send(text);
          b.close(CLOSE.authFailed, 'Pairing code refused');
        }
        this.browsers.clear();
        this.closeUpstream();
        this.emit('authFailed');
        return;
      case 'DEVICE_CONNECTED': {
        if (this.authTimer) clearTimeout(this.authTimer);
        this.authTimer = null;
        const reconnected = this.everLive;
        if (reconnected) this.reconnects += 1;
        this.everLive = true;
        this.attempts = 0;
        this.hello = text;
        this.lastError = null;
        this.lastLiveAt = Date.now();
        this.recent = [];
        if (typeof msg.deviceId === 'string' && this.boundDeviceId && msg.deviceId !== this.boundDeviceId) {
          // The identity check before the socket was opened passed, so this
          // is a device swap at the same address in the meantime.
          this.wrongDevice = { expected: this.boundDeviceId, found: msg.deviceId, at: Date.now() };
          this.lastError = 'Different glasses answered the event connection; disconnected.';
          this.emit('wrongDevice', this.wrongDevice);
          this.ws?.terminate();
          return;
        }
        this.setState('live');
        this.startHeartbeat();
        this.startStatusPoll();
        this.log(`device events: ${reconnected ? 'reconnected' : 'connected'}`);
        for (const b of this.browsers) b.send(text);
        this.emit('live', { reconnected });
        return;
      }
      default: {
        // The firmware sends each event once per connection; an identical
        // message seen again (e.g. replayed by a flaky link) is dropped.
        if (this.recent.includes(text)) return;
        this.recent.push(text);
        if (this.recent.length > 32) this.recent.shift();
        this.lastEventAt = Date.now();
        if (msg.event === 'VIDEO_STARTED') this.setRecording(true);
        else if (msg.event === 'VIDEO_COMPLETE' || msg.event === 'VIDEO_FAILED') this.setRecording(false);
        this.history.push({ at: this.lastEventAt, event: msg.event });
        if (this.history.length > 20) this.history.shift();
        for (const b of this.browsers) b.send(text);
        this.emit('event', msg);
      }
    }
  }

  startHeartbeat() {
    if (this.heartbeat) clearInterval(this.heartbeat);
    this.lastMessageAt = Date.now();
    this.heartbeat = setInterval(() => {
      const ws = this.ws;
      if (!ws) return;
      if (Date.now() - this.lastMessageAt > this.silenceMs) {
        this.lastError = 'The glasses stopped answering on the event connection.';
        ws.terminate();
        return;
      }
      if (ws.readyState === WebSocket.OPEN) ws.send('ping');
    }, this.heartbeatMs);
  }

  /** @param {'retrying' | 'wrongDevice'} [state] */
  scheduleRetry(state = 'retrying') {
    const base = Math.min(this.maxBackoffMs, 1000 * 2 ** this.attempts);
    const delay = Math.round(base * (0.8 + 0.4 * this.random()));
    this.attempts += 1;
    this.setState(state);
    this.retryTimer = setTimeout(() => {
      this.retryTimer = null;
      if (this.shouldRun()) this.connect();
      else this.setState('idle');
    }, delay);
  }

  closeUpstream() {
    const ws = this.ws;
    this.ws = null;
    this.connecting = false;
    this.connectSeq += 1; // cancels a pending identity check
    this.clearTimers();
    this.stopStatusPoll();
    if (ws) ws.terminate();
  }

  // ---- status cache -------------------------------------------------------------

  startStatusPoll() {
    this.stopStatusPoll();
    void this.pollStatus();
    this.statusTimer = setInterval(() => void this.pollStatus(), this.statusPollMs);
    this.statusTimer.unref?.();
  }

  stopStatusPoll() {
    if (this.statusTimer) clearInterval(this.statusTimer);
    this.statusTimer = null;
  }

  /** GET /api/status, unless a request to the glasses is in flight. */
  async pollStatus() {
    if (this.polling || this.inflight > 0 || this.state !== 'live') return;
    this.polling = true;
    try {
      const res = await this.deviceFetch({ method: 'GET', path: '/api/status', timeoutMs: 8000 });
      if (res.status !== 200) return;
      const data = pickStatus(JSON.parse(res.body.toString('utf8')));
      this.statusCache = { at: Date.now(), data };
      const rec = data.recording?.active === true || data.state === 'Recording';
      this.setRecording(rec);
      const info = this.gateway.info;
      const cardId = data.storage?.cardId;
      if (info?.mode === 'v2' && cardId !== undefined && cardId !== info.cardId) {
        // Another microSD card: the library lists it under its own cardId.
        await this.gateway.refreshInfo().catch(() => {});
        this.emit('card', this.gateway.info?.cardId ?? null);
      }
      this.emit('status', data);
    } catch {
      /* kept: the cache shows its age */
    } finally {
      this.polling = false;
    }
  }

  /** @param {boolean} on */
  setRecording(on) {
    if (this.recording === on) return;
    this.recording = on;
    this.log(`device: recording ${on ? 'started: media downloads pause' : 'ended: media downloads resume'}`);
    this.emit('recording', on);
  }

  /**
   * Ends the session: closes the device connection and every attached
   * browser, and forgets the code.
   * @param {number} code @param {string} reason
   */
  stop(code, reason) {
    this.closeUpstream();
    if (this.retryTimer) clearTimeout(this.retryTimer);
    if (this.idleTimer) clearTimeout(this.idleTimer);
    this.retryTimer = this.idleTimer = null;
    for (const b of this.browsers) b.close(code, reason);
    this.browsers.clear();
    this.code = null;
    this.boundDeviceId = null;
    this.wrongDevice = null;
    this.statusCache = null;
    this.setRecording(false);
    this.hello = null;
    this.attempts = 0;
    this.everLive = false;
    if (this.state !== 'authFailed' || code === CLOSE.gatewayDisconnected) this.setState('idle');
  }

  clearTimers() {
    if (this.authTimer) clearTimeout(this.authTimer);
    if (this.heartbeat) clearInterval(this.heartbeat);
    this.authTimer = null;
    this.heartbeat = null;
  }

  /** @param {SessionState} state */
  setState(state) {
    if (this.state === state) return;
    this.state = state;
    this.stateSince = Date.now();
    this.emit('state', state);
  }

  status() {
    return {
      state: this.state,
      since: this.stateSince,
      paired: this.code !== null,
      browsers: this.browsers.size,
      lastLiveAt: this.lastLiveAt || null,
      lastEventAt: this.lastEventAt || null,
      reconnects: this.reconnects,
      lastError: this.lastError,
      recentEvents: this.history.slice(-10).reverse(),
      wrongDevice: this.wrongDevice,
      recording: this.recording,
    };
  }
}

/**
 * @typedef {ReturnType<typeof pickStatus>} StatusSnapshot
 */

/** The parts of GET /api/status the overview shows (no secrets are in it). @param {any} b */
export function pickStatus(b) {
  const d = b?.device ?? {};
  const obj = (/** @type {unknown} */ v) => (v && typeof v === 'object' ? /** @type {Record<string, any>} */ (v) : null);
  const errors = obj(b?.errors);
  return {
    apiVersion: Number(b?.apiVersion) || null,
    state: typeof d.state === 'string' ? d.state : null,
    firmware: typeof d.firmware === 'string' ? d.firmware : null,
    fault: typeof d.fault === 'string' ? d.fault : null,
    uptimeMs: Number.isFinite(d.uptimeMs) ? d.uptimeMs : null,
    bootId: typeof d.bootId === 'string' ? d.bootId : null,
    lastPhotoId: Number.isInteger(d.lastPhotoId) ? d.lastPhotoId : null,
    lastVideoId: Number.isInteger(d.lastVideoId) ? d.lastVideoId : null,
    counters: { photosSaved: d.photosSaved ?? null, captureFailures: d.captureFailures ?? null, saveFailures: d.saveFailures ?? null, requestsRejected: d.requestsRejected ?? null },
    recording: obj(d.recording),
    camera: obj(b?.camera),
    storage: obj(b?.storage),
    display: obj(b?.display),
    wifi: obj(b?.network?.wifi),
    mdns: obj(b?.network?.mdns),
    internet: obj(b?.network?.internet),
    time: obj(b?.time),
    diagnostics: obj(b?.diagnostics),
    errors: errors ? { warnings: errors.warnings ?? 0, errors: errors.errors ?? 0, criticals: errors.criticals ?? 0, recent: Array.isArray(errors.recent) ? errors.recent.slice(0, 5) : [] } : null,
  };
}

/** @param {unknown} err */
function describe(err) {
  const code = /** @type {{ code?: string }} */ (err)?.code;
  if (code === 'ECONNREFUSED') return 'The glasses refused the event connection.';
  if (code === 'EHOSTUNREACH' || code === 'ENETUNREACH' || code === 'ETIMEDOUT') return 'The glasses cannot be reached.';
  return 'The event connection failed.';
}
