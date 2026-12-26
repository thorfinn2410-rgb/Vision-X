#!/usr/bin/env node
// Hardware acceptance checks for the real VisionX glasses: STRICTLY READ-ONLY.
//
// The script uses only HTTP GET requests and listens on the event WebSocket
// (after the auth message every client sends). It never POSTs, PUTs or
// DELETEs anything on the glasses: no capture, no display, no pairing request,
// no settings. Downloads go to a new temporary folder, and only the files it
// downloaded there are deleted again.
//
//   node scripts/hw-acceptance.mjs [--address visionx.local] [--guided]
//        [--report <file.json>] [--step-timeout <s>] [--quiet <s>] [--dry-run]
//
// The pairing code comes from the VISIONX_CODE environment variable or a
// hidden prompt. It is never printed, logged or written to the report.
// --dry-run runs everything against the mock device (mock/mockDevice.js)
// in-process; in guided mode the mock plays the wearer's part.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import readline from 'node:readline';
import { fileURLToPath } from 'node:url';
import zlib from 'node:zlib';
import { WebSocket } from 'ws';
import { defaultStateDir } from '../server/background/store.js';
import { parseInfo } from '../server/device/gateway.js';
import { normalizeCode } from '../server/device/session.js';
import { resolveTarget } from '../server/device/target.js';
import { deviceRequest, readJson } from '../server/device/upstream.js';
import { checkFileStructure } from '../server/library/library.js';

const REQUIRED_FEATURES = ['range', 'crc32', 'after', 'mediaIndex', 'analysisGuard'];
const MAX_DOWNLOAD_BYTES = 64 * 1024 * 1024;

/** @typedef {'PASS' | 'FAIL' | 'SKIPPED'} Result */
/** @typedef {{ id: string, name: string, result: Result, detail: string, ms: number }} Check */

/** @param {string[]} argv */
export function parseArgs(argv) {
  /** @type {{ address: string, guided: boolean, report: string | null, stepTimeoutS: number | null, quietS: number | null, dryRun: boolean, help: boolean }} */
  const o = { address: 'visionx.local', guided: false, report: null, stepTimeoutS: null, quietS: null, dryRun: false, help: false };
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    const value = () => {
      const v = argv[++i];
      if (v === undefined) throw new Error(`${a} needs a value`);
      return v;
    };
    if (a === '--address') o.address = value();
    else if (a === '--guided') o.guided = true;
    else if (a === '--report') o.report = value();
    else if (a === '--step-timeout') o.stepTimeoutS = Number(value());
    else if (a === '--quiet') o.quietS = Number(value());
    else if (a === '--dry-run') o.dryRun = true;
    else if (a === '--help' || a === '-h') o.help = true;
    else throw new Error(`Unknown option ${a} (see --help)`);
  }
  return o;
}

const HELP = `VisionX hardware acceptance (read-only: GET requests and the event WebSocket only)

  node scripts/hw-acceptance.mjs [options]

  --address <host>      the glasses (default visionx.local; an IP address works too)
  --guided              also walk through the manual steps (taps, hold, encoder, OLED)
  --report <file>       where to write the JSON report (default: the gateway state folder)
  --step-timeout <s>    how long a guided step waits for its event (default 30)
  --quiet <s>           how long "nothing must happen" steps watch (default 8)
  --dry-run             run against the mock device instead of the glasses

The pairing code is read from VISIONX_CODE or asked for without echo. It is
never printed, logged or written to the report.`;

/**
 * Runs the checks. Everything the user sees goes through `out`; prompts
 * through `ask` (null: not interactive, prompts are skipped).
 * @param {ReturnType<typeof parseArgs>} opts
 * @param {{ out?: (line: string) => void, ask?: ((q: string) => Promise<string>) | null, askHidden?: ((label: string) => Promise<string>) | null, code?: string | null, env?: NodeJS.ProcessEnv, mockDevice?: any }} [io]
 * `mockDevice` (tests): the mock to use for --dry-run instead of a new one; it is left running.
 */
export async function runAcceptance(opts, io = {}) {
  const out = io.out ?? ((line) => console.log(line));
  const env = io.env ?? process.env;
  /** @type {Check[]} */
  const checks = [];
  const startedAt = new Date();
  /** @type {any} */
  let mock = null;
  let address = opts.address;
  let code = io.code ?? null;
  if (opts.dryRun) {
    const { createMockDevice } = await import('../mock/mockDevice.js');
    mock = io.mockDevice ?? createMockDevice();
    const port = io.mockDevice ? mock.server.address().port : await mock.listen(0, '127.0.0.1');
    address = `127.0.0.1:${port}`;
    code = mock.token; // the mock's own code; never shown either
    out('DRY RUN against the mock device (not the glasses; synthetic media).');
  }
  const ask = opts.dryRun ? null : (io.ask ?? null);
  if (!code && ask && io.askHidden) code = (await io.askHidden('Pairing code (input hidden; Enter skips the checks that need it): ')) || null;
  const stepTimeoutMs = 1000 * (opts.stepTimeoutS ?? (opts.dryRun ? 3 : 30));
  const quietMs = 1000 * (opts.quietS ?? (opts.dryRun ? 1 : 8));
  const secret = code ? normalizeCode(code) : null;

  /** @param {string} id @param {string} name @param {() => Promise<{ result: Result, detail?: string }>} fn */
  async function check(id, name, fn) {
    const t0 = Date.now();
    /** @type {Check} */
    let c;
    try {
      const r = await fn();
      c = { id, name, result: r.result, detail: r.detail ?? '', ms: Date.now() - t0 };
    } catch (err) {
      c = { id, name, result: 'FAIL', detail: err instanceof Error ? err.message : String(err), ms: Date.now() - t0 };
    }
    if (secret && c.detail.toUpperCase().replace(/[\s-]/g, '').includes(secret)) c.detail = '(detail withheld: it contained the pairing code)';
    checks.push(c);
    out(`${c.result.padEnd(7)} ${c.name}${c.detail ? `  (${c.detail})` : ''}`);
    return c;
  }
  const skip = (/** @type {string} */ detail) => ({ result: /** @type {Result} */ ('SKIPPED'), detail });
  const pass = (/** @type {string} */ detail = '') => ({ result: /** @type {Result} */ ('PASS'), detail });
  const fail = (/** @type {string} */ detail) => ({ result: /** @type {Result} */ ('FAIL'), detail });

  /** @type {import('../server/device/target.js').DeviceTarget | null} */
  let target = null;
  /** @type {ReturnType<typeof parseInfo> | null} */
  let info = null;
  /** @type {any} */
  let status = null;
  const tempDir = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-hw-'));
  /** @type {string[]} */
  const tempFiles = [];
  /** @type {any} */
  let ws = null;

  // The only way this script talks HTTP to the glasses: GET, nothing else.
  /** @param {string} p @param {{ auth?: boolean, headers?: Record<string, string>, timeoutMs?: number }} [o] */
  const get = (p, o = {}) =>
    deviceRequest({
      target: /** @type {import('../server/device/target.js').DeviceTarget} */ (target),
      method: 'GET',
      path: p,
      headers: { ...(o.auth !== false && secret ? { Authorization: `Bearer ${secret}` } : {}), ...(o.headers ?? {}) },
      timeoutMs: o.timeoutMs ?? 10_000,
    });
  /** @param {string} p */
  const getJson = async (p) => {
    const res = await get(p);
    const body = await readJson(res).catch(() => null);
    if (res.statusCode !== 200) throw new Error(`GET ${p}: HTTP ${res.statusCode}${body?.error?.code ? ` ${body.error.code}` : ''}`);
    return body;
  };

  /**
   * Downloads one media file into the temp folder and checks size, CRC-32
   * over [crcOffset, end) and the structure.
   * @param {'photo' | 'video'} kind @param {any} item
   */
  async function verifyDownload(kind, item) {
    const file = path.join(tempDir, String(item.name).replace(/[^A-Za-z0-9_.-]/g, '_'));
    tempFiles.push(file);
    const res = await get(`/api/${kind === 'photo' ? 'photos' : 'videos'}/${item.id}`, { timeoutMs: 60_000 });
    if (res.statusCode !== 200) {
      res.resume();
      throw new Error(`HTTP ${res.statusCode}`);
    }
    const offset = Number.isInteger(item.crcOffset) ? item.crcOffset : 0;
    let crc = 0;
    let pos = 0;
    const sink = fs.createWriteStream(file, { mode: 0o600 });
    await new Promise((resolve, reject) => {
      res.on('data', (/** @type {Buffer} */ chunk) => {
        if (pos + chunk.length > offset) crc = zlib.crc32(pos >= offset ? chunk : chunk.subarray(offset - pos), crc);
        pos += chunk.length;
        if (pos > MAX_DOWNLOAD_BYTES) res.destroy(new Error('the file is larger than 64 MB'));
        sink.write(chunk);
      });
      res.on('end', resolve);
      res.on('error', reject);
    });
    await new Promise((resolve) => sink.end(resolve));
    const problems = [];
    if (pos !== item.sizeBytes) problems.push(`size ${pos} bytes, the listing says ${item.sizeBytes}`);
    const got = (crc >>> 0).toString(16).padStart(8, '0');
    const crcText = typeof item.crc32 === 'string' ? (got === item.crc32 ? `CRC-32 ${got} ok (offset ${offset})` : null) : 'no CRC listed (older file)';
    if (crcText === null) problems.push(`CRC-32 ${got}, the listing says ${item.crc32} (offset ${offset})`);
    const { problem, video } = await checkFileStructure(kind, file, pos);
    if (problem) problems.push(`structure: ${problem.reason} (${problem.detail})`);
    if (problems.length) return fail(`${item.name}: ${problems.join('; ')}`);
    const extra = video ? `, ${video.frames} frames, ${video.width}x${video.height}, ${(video.durationMs / 1000).toFixed(1)} s` : '';
    return pass(`${item.name}: ${pos} bytes, ${crcText}, structure ok${extra}`);
  }

  try {
    // 1. Find the glasses.
    await check('resolve', `Resolve ${address}`, async () => {
      target = await resolveTarget(address, { allowLoopbackDevice: opts.dryRun, deviceAllowlist: (env.VISIONX_DEVICE_ALLOWLIST ?? '').split(',').map((s) => s.trim()).filter(Boolean) });
      return pass(`${target.label} → ${target.address}`);
    });
    if (!target) return finish();

    // 2. Identity (public).
    await check('info', 'GET /api/info: VisionX protocol v2 with the features the Companion needs', async () => {
      const res = await get('/api/info', { auth: false });
      const body = await readJson(res);
      info = parseInfo(body);
      const missing = REQUIRED_FEATURES.filter((f) => !info?.features.includes(f));
      if (info.apiVersion !== 2 || info.mode !== 'v2') return fail(`apiVersion ${info.apiVersion}, firmware ${info.firmware}: update to firmware 1.5.0`);
      if (missing.length) return fail(`missing features: ${missing.join(', ')}`);
      return pass(`firmware ${info.firmware}, ${info.deviceId}, window ${info.displayWindowPages} pages, features ${info.features.join(' ')}`);
    });
    await check('window', 'Display window is 7 pages (Companion answer windows)', async () =>
      !info ? skip('no /api/info') : info.displayWindowPages === 7 ? pass() : fail(`displayWindowPages ${info.displayWindowPages}`),
    );

    // 3. Everything else needs the pairing code (never shown).
    if (!secret) {
      for (const [id, name] of [['status', 'GET /api/status'], ['list', 'Media listing'], ['photo', 'Newest photo'], ['video', 'Newest video']]) {
        await check(id, name, async () => skip('no pairing code (set VISIONX_CODE or type it at the prompt)'));
      }
      return finish();
    }

    await check('status', 'GET /api/status with the pairing code', async () => {
      status = await getJson('/api/status');
      const d = status?.device ?? {};
      if (info?.bootId && d.bootId !== info.bootId) return fail(`bootId ${d.bootId} differs from /api/info ${info.bootId}`);
      return pass(`state ${d.state}, firmware ${d.firmware}, card ${status?.storage?.state ?? 'unknown'}, ${status?.storage?.imageCount ?? '?'} photos, ${status?.storage?.videoCount ?? '?'} videos`);
    });

    // 4. Listing.
    /** @type {any[]} */
    let photos = [];
    /** @type {any[]} */
    let videos = [];
    await check('list', 'Media listing (newest first) with the v2 item fields', async () => {
      photos = (await getJson('/api/photos?limit=10'))?.photos ?? [];
      videos = (await getJson('/api/videos?limit=10'))?.videos ?? [];
      const lacking = [...photos, ...videos].filter((i) => !('crc32' in i) || !('crcOffset' in i) || !('capturedAt' in i) || !('timeValid' in i));
      if (lacking.length) return fail(`${lacking.length} item(s) without crc32/crcOffset/capturedAt/timeValid`);
      const sorted = photos.every((p, i) => i === 0 || photos[i - 1].id > p.id);
      if (!sorted) return fail('photos are not newest first');
      return pass(`${photos.length} photo(s), ${videos.length} video(s) on the first page`);
    });
    await check('after', 'Incremental listing with after= (oldest first)', async () => {
      if (photos.length < 3) return skip('fewer than 3 photos on the card');
      const after = photos[2].id - 1;
      const page = (await getJson(`/api/photos?after=${after}&limit=2`))?.photos ?? [];
      const ok = page.length === 2 && page[0].id === photos[2].id && page[1].id === photos[1].id;
      return ok ? pass(`after=${after} → ${page.map((/** @type {any} */ p) => p.id).join(', ')}`) : fail(`after=${after} gave ${JSON.stringify(page.map((/** @type {any} */ p) => p.id))}`);
    });

    // 5. Downloads and integrity.
    await check('photo', 'Newest photo: download, size, CRC-32, JPEG structure', async () => (photos[0] ? verifyDownload('photo', photos[0]) : skip('no photo on the card')));
    await check('range', 'Range request (resumed downloads)', async () => {
      if (!photos[0]) return skip('no photo on the card');
      const res = await get(`/api/photos/${photos[0].id}`, { headers: { Range: 'bytes=0-99' } });
      const parts = [];
      for await (const chunk of res) parts.push(chunk);
      const bytes = Buffer.concat(parts).length;
      const range = String(res.headers['content-range'] ?? '');
      return res.statusCode === 206 && bytes === 100 && range === `bytes 0-99/${photos[0].sizeBytes}` ? pass(range) : fail(`HTTP ${res.statusCode}, ${bytes} bytes, Content-Range "${range}"`);
    });
    await check('video', 'Newest video: download, size, CRC-32, AVI structure', async () => (videos[0] ? verifyDownload('video', videos[0]) : skip('no video on the card')));

    // 6. Guided manual steps.
    if (opts.guided) await guided();
    return finish();
  } finally {
    ws?.terminate();
    for (const f of tempFiles) fs.rmSync(f, { force: true });
    try {
      fs.rmdirSync(tempDir);
    } catch {
      /* not empty: something else wrote there; leave it */
    }
    if (mock && !io.mockDevice) await mock.close();
  }

  async function guided() {
    /** @type {any[]} */
    const events = [];
    /** @type {Array<() => void>} */
    const waiters = [];
    const connected = await check('ws', 'Event WebSocket: authenticated (DEVICE_CONNECTED)', async () => {
      const t = /** @type {import('../server/device/target.js').DeviceTarget} */ (target);
      ws = new WebSocket(`ws://${t.address}:${t.port}/ws`, { handshakeTimeout: 5000, perMessageDeflate: false, maxPayload: 8192 });
      ws.on('message', (/** @type {Buffer} */ data, /** @type {boolean} */ binary) => {
        if (binary) return;
        try {
          events.push({ at: Date.now(), ...JSON.parse(data.toString()) });
        } catch {
          return;
        }
        for (const w of waiters.splice(0)) w();
      });
      ws.on('error', () => {});
      await new Promise((resolve, reject) => {
        ws.once('open', resolve);
        ws.once('error', reject);
      });
      ws.send(JSON.stringify({ type: 'auth', token: secret }));
      const hello = await waitFor((e) => e.event === 'DEVICE_CONNECTED' || e.event === 'AUTH_FAILED', 0, 6000);
      if (!hello) return fail('no DEVICE_CONNECTED within 6 s');
      if (hello.event === 'AUTH_FAILED') return fail('AUTH_FAILED: the glasses refused the code');
      const ping = setInterval(() => ws?.readyState === WebSocket.OPEN && ws.send('ping'), 15_000);
      ping.unref?.();
      return pass(`firmware ${hello.firmware}, ${hello.deviceId ?? 'no deviceId'}`);
    });
    if (connected.result !== 'PASS') return;

    /** @param {(e: any) => boolean} test @param {number} from @param {number} timeoutMs */
    function waitFor(test, from, timeoutMs) {
      return new Promise((resolve) => {
        const deadline = Date.now() + timeoutMs;
        const look = () => {
          const found = events.slice(from).find(test);
          if (found) return resolve(found);
          if (Date.now() >= deadline) return resolve(null);
          const timer = setTimeout(look, Math.min(250, deadline - Date.now()));
          waiters.push(() => {
            clearTimeout(timer);
            look();
          });
        };
        look();
      });
    }
    /** Shows the step; in a real run waits for Enter (s skips). @param {string} text @returns {Promise<boolean>} */
    async function step(text) {
      out(`\nSTEP  ${text}`);
      if (opts.dryRun) return true;
      if (!ask) return false;
      const a = (await ask('      Press Enter, then do it now (s + Enter skips): ')).trim().toLowerCase();
      return a !== 's';
    }
    /** @param {string} id @param {string} question */
    async function observe(id, question) {
      await check(id, `OLED: ${question}`, async () => {
        if (opts.dryRun) return skip('dry run: no OLED to look at');
        if (!ask) return skip('not interactive');
        for (;;) {
          const a = (await ask(`      ${question} [y/n/s] `)).trim().toLowerCase();
          if (a === 'y') return pass('confirmed by the tester');
          if (a === 'n') return fail('the tester saw something else');
          if (a === 's') return skip('skipped by the tester');
        }
      });
    }
    const unattended = (/** @type {string} */ id, /** @type {string} */ name) => check(id, name, async () => skip('not interactive'));

    // Double tap → CAPTURE_COMPLETE, and the new photo verified.
    if (await step('Double-tap the touch pad once (one photo).')) {
      const from = events.length;
      if (opts.dryRun) mock.doubleTap();
      let photo = null;
      await check('double-tap', 'Double tap → CAPTURE_COMPLETE (source touch, crc32 set)', async () => {
        const e = await waitFor((x) => x.event === 'CAPTURE_COMPLETE', from, stepTimeoutMs);
        if (!e) return fail(`no CAPTURE_COMPLETE within ${stepTimeoutMs / 1000} s`);
        photo = e.photo;
        if (e.source !== 'touch') return fail(`source ${e.source}`);
        if (typeof e.photo?.crc32 !== 'string') return fail('crc32 missing');
        return pass(`${e.photo.name}, ${e.photo.sizeBytes} bytes`);
      });
      await check('double-tap-file', 'The new photo downloads intact', async () => (photo ? verifyDownload('photo', photo) : skip('no new photo')));
      await observe('oled-photo', 'Did the OLED show "Photo saved" and the photo name?');
    } else await unattended('double-tap', 'Double tap → CAPTURE_COMPLETE');

    // 1 s hold → VIDEO_STARTED; again → VIDEO_STOPPING, VIDEO_COMPLETE.
    if (await step('Hold the touch pad for 1 s to start a recording.')) {
      const from = events.length;
      if (opts.dryRun) mock.hold();
      await check('hold-start', '1 s hold → VIDEO_STARTED (30 s maximum)', async () => {
        const e = await waitFor((x) => x.event === 'VIDEO_STARTED', from, stepTimeoutMs);
        return e ? pass(`durationMs ${e.durationMs}`) : fail(`no VIDEO_STARTED within ${stepTimeoutMs / 1000} s`);
      });
      await observe('oled-rec', 'Did the OLED show "REC 0:01", "Recording video", "Hold 1 s to stop"?');
      const stopped = await step('Release, wait 3 s, then hold the touch pad for 1 s again to stop.');
      let video = null;
      await check('hold-stop', 'Second 1 s hold → VIDEO_STOPPING, then VIDEO_COMPLETE (crcOffset 224)', async () => {
        if (!stopped) return skip('skipped by the tester');
        const from2 = events.length;
        if (opts.dryRun) setTimeout(() => mock.hold(), 200);
        const stopping = await waitFor((x) => x.event === 'VIDEO_STOPPING', from2, stepTimeoutMs);
        const done = await waitFor((x) => x.event === 'VIDEO_COMPLETE' || x.event === 'VIDEO_FAILED', from2, stepTimeoutMs + 10_000);
        if (!done) return fail('no VIDEO_COMPLETE');
        if (done.event === 'VIDEO_FAILED') return fail(`VIDEO_FAILED (${done.stage} ${done.code})`);
        video = done.video;
        if (done.video?.crcOffset !== 224) return fail(`crcOffset ${done.video?.crcOffset}`);
        return pass(`${stopping ? 'VIDEO_STOPPING, then ' : 'no VIDEO_STOPPING, '}${done.video.name}, ${done.video.frames} frames, ${done.video.durationMs} ms`);
      });
      await check('hold-file', 'The new video downloads intact', async () => (video ? verifyDownload('video', video) : skip('no new video')));
      await observe('oled-video', 'Did the OLED show "Saving video..." and then "Video saved" with the name?');
    } else await unattended('hold-start', '1 s hold → VIDEO_STARTED');

    // Triple tap and 4+ taps → nothing.
    // (In a dry run nothing is simulated here: like the firmware, the mock does nothing on these.)
    for (const [id, text] of /** @type {const} */ ([
      ['triple-tap', 'Triple-tap the touch pad.'],
      ['many-taps', 'Tap the touch pad 4 to 6 times quickly.'],
    ])) {
      if (await step(text)) {
        const from = events.length;
        await check(id, `${text.replace(/\.$/, '')} → no photo and no video within ${quietMs / 1000} s`, async () => {
          await new Promise((r) => setTimeout(r, quietMs));
          const got = events.slice(from).filter((e) => ['CAPTURE_COMPLETE', 'VIDEO_STARTED'].includes(e.event));
          return got.length ? fail(got.map((e) => e.event).join(', ')) : pass();
        });
        await observe(`oled-${id}`, 'Did the OLED stay unchanged?');
      } else await unattended(id, text);
    }

    // Encoder long press → ANALYZE_MEDIA (nothing answers it here).
    let others = 0;
    try {
      const st = await getJson('/api/status');
      others = Math.max(0, Number(st?.network?.clients?.webSocket ?? 1) - 1) + Number(st?.network?.clients?.bluetooth ?? 0);
    } catch {
      /* unknown */
    }
    let longPress = true;
    if (others > 0 && ask) {
      out(`      ${others} other client(s) are connected to the glasses (probably the Companion). A long press makes it run an AI request, billed if a real Gemini key is saved.`);
      longPress = (await ask('      Do the long-press step anyway? [y/N] ')).trim().toLowerCase() === 'y';
    }
    if (longPress && (await step('Long-press the encoder knob (about 1 s).'))) {
      const from = events.length;
      if (opts.dryRun) mock.longPress();
      await check('long-press', 'Encoder long press → ANALYZE_MEDIA with requestId and bootId', async () => {
        const e = await waitFor((x) => x.event === 'ANALYZE_MEDIA', from, stepTimeoutMs);
        if (!e) return fail(`no ANALYZE_MEDIA within ${stepTimeoutMs / 1000} s`);
        if (!Number.isInteger(e.requestId)) return fail('requestId missing');
        if (info?.bootId && e.bootId !== info.bootId) return fail(`bootId ${e.bootId}, /api/info says ${info.bootId}`);
        return pass(`requestId ${e.requestId}, photo ${e.photoId}, video ${e.videoId}`);
      });
      await observe('oled-analyze', 'Did the OLED show "AI request sent", "Analyzing recent media..."?');
      out('      Nothing answers this request here. The glasses release it when this script disconnects (no companion connected) or after 120 s.');
    } else await check('long-press', 'Encoder long press → ANALYZE_MEDIA', async () => skip(longPress ? 'skipped by the tester' : 'another client would answer it'));

    // Encoder rotation.
    if (await step('Turn the encoder knob one or two detents.')) {
      const from = events.length;
      if (opts.dryRun) mock.rotate(1);
      await check('rotation', 'Encoder rotation → ENCODER_ROTATION', async () => {
        const e = await waitFor((x) => x.event === 'ENCODER_ROTATION', from, stepTimeoutMs);
        return e ? pass(`delta ${e.delta}, position ${e.position}`) : fail(`no ENCODER_ROTATION within ${stepTimeoutMs / 1000} s`);
      });
    } else await unattended('rotation', 'Encoder rotation → ENCODER_ROTATION');
  }

  function finish() {
    const finishedAt = new Date();
    const summary = { pass: 0, fail: 0, skipped: 0 };
    for (const c of checks) summary[c.result === 'PASS' ? 'pass' : c.result === 'FAIL' ? 'fail' : 'skipped'] += 1;
    const report = {
      tool: 'visionx-hw-acceptance',
      version: 1,
      dryRun: opts.dryRun,
      guided: opts.guided,
      startedAt: startedAt.toISOString(),
      finishedAt: finishedAt.toISOString(),
      glasses: {
        address: /** @type {any} */ (target)?.label ?? address,
        resolvedTo: /** @type {any} */ (target)?.address ?? null,
        firmware: /** @type {any} */ (info)?.firmware ?? null,
        deviceId: /** @type {any} */ (info)?.deviceId ?? null,
        apiVersion: /** @type {any} */ (info)?.apiVersion ?? null,
      },
      summary,
      checks,
    };
    const text = `${JSON.stringify(report, null, 2)}\n`;
    const leaked = secret && text.toUpperCase().replace(/[\s-]/g, '').includes(secret);
    const file = opts.report ?? (opts.dryRun ? path.join(os.tmpdir(), `visionx-hw-acceptance-dry-run-${stamp(startedAt)}.json`) : path.join(defaultStateDir(env), 'hw-acceptance', `report-${stamp(startedAt)}.json`));
    if (leaked) {
      out('The report was NOT written: it would have contained the pairing code.');
    } else {
      fs.mkdirSync(path.dirname(file), { recursive: true, mode: 0o700 });
      fs.writeFileSync(file, text, { mode: 0o600 });
      out(`\nReport: ${file}`);
    }
    out(`${summary.pass} passed, ${summary.fail} failed, ${summary.skipped} skipped`);
    return { report, file: leaked ? null : file, tempDir };
  }
}

/** @param {Date} d */
const stamp = (d) => d.toISOString().replace(/[:.]/g, '-');

/** Reads a line without echoing it (the pairing code). @param {string} label @returns {Promise<string>} */
function hiddenPrompt(label) {
  const stdin = process.stdin;
  if (!stdin.isTTY) return Promise.resolve('');
  process.stdout.write(label);
  return new Promise((resolve) => {
    let value = '';
    stdin.setRawMode(true);
    stdin.resume();
    stdin.setEncoding('utf8');
    /** @param {string} chunk */
    const onData = (chunk) => {
      for (const ch of chunk) {
        if (ch === '\r' || ch === '\n') return done();
        if (ch === '\u0003') {
          stdin.setRawMode(false);
          process.stdout.write('\n');
          process.exit(130);
        }
        if (ch === '\u007f' || ch === '\b') value = value.slice(0, -1);
        else value += ch;
      }
    };
    const done = () => {
      stdin.off('data', onData);
      stdin.setRawMode(false);
      stdin.pause();
      process.stdout.write('\n');
      resolve(value.trim());
    };
    stdin.on('data', onData);
  });
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  let opts;
  try {
    opts = parseArgs(process.argv.slice(2));
  } catch (err) {
    console.error(err instanceof Error ? err.message : String(err));
    process.exit(2);
  }
  if (opts.help) {
    console.log(HELP);
    process.exit(0);
  }
  const interactive = process.stdin.isTTY === true;
  /** @type {readline.Interface | null} */
  let rl = null;
  const ask = interactive
    ? (/** @type {string} */ q) => {
        rl ??= readline.createInterface({ input: process.stdin, output: process.stdout });
        return new Promise((resolve) => /** @type {readline.Interface} */ (rl).question(q, resolve));
      }
    : null;
  const askHidden = async (/** @type {string} */ label) => {
    rl?.close();
    rl = null;
    return hiddenPrompt(label);
  };
  const code = process.env.VISIONX_CODE?.trim() || null;
  runAcceptance(opts, { ask, code, askHidden })
    .then(({ report }) => {
      rl?.close();
      process.exit(report.summary.fail ? 1 : 0);
    })
    .catch((err) => {
      rl?.close();
      console.error(`hw-acceptance: ${err instanceof Error ? err.message : String(err)}`);
      process.exit(2);
    });
}
