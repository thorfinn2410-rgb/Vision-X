// BLETransport against a SIMULATED device (src/test/fakeBluetooth.ts):
// the website's framing, request/response, authentication, events and
// reconnection. Not a hardware test.

import { afterEach, describe, expect, it, vi } from 'vitest';
import { CODE } from '../../test/fakeTransport';
import { fakeNavigator, SimulatedVisionX } from '../../test/fakeBluetooth';
import { memoryStorage } from '../../test/fakeTransport';
import { BLETransport, browserBluetoothSupport, operationFor } from '../BLETransport';
import { ConnectionManager } from '../ConnectionManager';
import { FakeTransport } from '../../test/fakeTransport';
import type { DeviceEvent } from '../../api/types';
import type { LiveState } from '../types';
import { buildFrames, frameCount, maxFrameForMtu, Reassembler } from './framing';

const enc = new TextEncoder();

describe('VXB2 framing (shared vectors with the firmware test)', () => {
  it('splits {"v":1,"id":1,"op":"ping"} into two 20-byte-limited frames', () => {
    const msg = enc.encode('{"v":1,"id":1,"op":"ping"}');
    expect(msg.length).toBe(26);
    const frames = buildFrames(msg, 20, 7);
    expect(frames.map((f) => f.length)).toEqual([20, 14]);
    expect([...frames[0].subarray(0, 4)]).toEqual([0x21, 0x07, 0x00, 0x00]);
    expect([...frames[1].subarray(0, 4)]).toEqual([0x22, 0x07, 0x00, 0x01]);
    expect(frameCount(5, 20)).toBe(1);
    expect(frameCount(0, 20)).toBe(0);
    expect(frameCount(5, 4)).toBe(0);
    expect(frameCount(65536, 5)).toBe(65536);
    expect(frameCount(65537, 5)).toBe(0);
  });

  it('uses min(MTU - 3, 512) as the frame size', () => {
    expect([0, 22, 23, 185, 515, 517, 65535].map(maxFrameForMtu)).toEqual([20, 20, 20, 182, 512, 512, 512]);
  });

  it('reassembles at many frame sizes and rejects bad frames', () => {
    const msg = enc.encode('x'.repeat(700));
    for (let size = 5; size <= 262; size += 37) {
      const r = new Reassembler(1024);
      const results = buildFrames(msg, size, 3).map((f) => r.feed(f));
      expect(results.at(-1)).toBe('message');
      // Compare contents: jsdom's TextEncoder returns arrays from another realm.
      expect(new TextDecoder().decode(r.message ?? new Uint8Array())).toBe('x'.repeat(700));
    }
    const r = new Reassembler(8);
    expect(r.feed(new Uint8Array([0x23, 1, 0, 0]))).toBe('badHeader');
    expect(r.feed(new Uint8Array([0x13, 1, 0x78]))).toBe('badVersion'); // version 1
    expect(r.feed(new Uint8Array([0x27, 1, 0, 0, 0x78]))).toBe('badHeader');
    expect(r.feed(new Uint8Array([0x23, 1, 0, 1, 0x78]))).toBe('badHeader'); // START with index 1
    expect(r.feed(new Uint8Array([0x23, 1, 0, 0, ...enc.encode('123456789')]))).toBe('tooLarge');
    expect(r.feed(new Uint8Array([0x23, 9, 0, 0, 0x6f, 0x6b]))).toBe('message');
  });

  // Fragment i (0..3) of "aabbccdd" with counter c.
  const frag = (c: number, i: number) =>
    new Uint8Array([0x20 | (i === 0 ? 1 : 0) | (i === 3 ? 2 : 0), c, 0, i, 0x61 + i, 0x61 + i]);

  it('detects missing, duplicate and out-of-order fragments and unexpected continuations', () => {
    const r = new Reassembler(64);
    expect([1, 2].map((i) => r.feed(frag(5, i)))).toEqual(['outOfSequence', 'discarded']);
    expect([0, 1, 3, 2].map((i) => r.feed(frag(1, i)))).toEqual(['partial', 'partial', 'missing', 'discarded']);
    expect([0, 1, 1, 2, 3].map((i) => r.feed(frag(2, i)))).toEqual(['partial', 'partial', 'duplicate', 'discarded', 'discarded']);
    expect([0, 0].map((i) => r.feed(frag(3, i)))).toEqual(['partial', 'duplicate']);
    expect([0, 2, 1, 3].map((i) => r.feed(frag(4, i)))).toEqual(['partial', 'missing', 'discarded', 'discarded']);
    expect(r.feed(frag(6, 0))).toBe('partial');
    expect(r.feed(frag(7, 1))).toBe('outOfSequence'); // another counter
    expect([0, 1, 2, 3].map((i) => r.feed(frag(8, i)))).toEqual(['partial', 'partial', 'partial', 'message']);
    expect(new TextDecoder().decode(r.message ?? new Uint8Array())).toBe('aabbccdd');
  });

  it('takes a new START after an unfinished message (the sender gave up on it)', () => {
    const r = new Reassembler(64);
    expect([0, 1].map((i) => r.feed(frag(1, i)))).toEqual(['partial', 'partial']);
    expect([0, 1, 2, 3].map((i) => r.feed(frag(2, i))).at(-1)).toBe('message');
    expect(new TextDecoder().decode(r.message ?? new Uint8Array())).toBe('aabbccdd');
  });
});

describe('operation mapping', () => {
  it('maps the supported calls and refuses Wi-Fi-only ones', () => {
    expect(operationFor('GET', '/api/status')?.body).toEqual({ op: 'status' });
    expect(operationFor('POST', '/api/display', { json: { text: 'Hi', durationMs: 5000 } })?.body).toEqual({ op: 'display', text: 'Hi', durationMs: 5000 });
    expect(operationFor('GET', '/api/photos', { query: { limit: 50 } })?.body).toMatchObject({ op: 'photos', limit: 10 });
    expect(operationFor('POST', '/api/display/bitmap')).toBeNull();
    expect(operationFor('GET', '/api/network')).toBeNull();
    expect(operationFor('GET', '/api/videos')).toBeNull();
  });
});

describe('browser support detection', () => {
  it('explains missing Web Bluetooth and insecure pages', async () => {
    expect((await browserBluetoothSupport({} as Navigator, true)).reason).toMatch(/Safari/);
    expect((await browserBluetoothSupport({ bluetooth: {} } as unknown as Navigator, false)).reason).toMatch(/secure page/);
    expect((await browserBluetoothSupport({ bluetooth: {} } as unknown as Navigator, true)).supported).toBe(true);
  });
});

function transportFor(sim: SimulatedVisionX | null, opts: { cancel?: boolean } = {}) {
  return new BLETransport(() => fakeNavigator(sim, opts), () => true);
}

describe('BLETransport with a simulated device', () => {
  afterEach(() => vi.useRealTimers());

  it('connects, authenticates with the pairing code and reads the status', async () => {
    const sim = new SimulatedVisionX();
    sim.mtu = 185;
    const t = transportFor(sim);
    const result = await t.connect();
    expect(result.info.firmware).toBe('1.3.0-dev');
    expect(result.address).toBe('VisionX (Bluetooth)');
    t.setCredentials(CODE);
    const status = await t.call<{ apiVersion: number }>('GET', '/api/status');
    expect(status.apiVersion).toBe(1);
    expect(sim.requests.map((r) => r.op)).toEqual(['info', 'auth', 'status']);
    expect(sim.requests[1]).toMatchObject({ v: 1, token: CODE });
  });

  it('works at the minimum MTU (20-byte frames) with a 480-byte OLED text', async () => {
    const sim = new SimulatedVisionX();
    const t = transportFor(sim);
    await t.connect();
    t.setCredentials(CODE);
    const text = 'é'.repeat(240); // 480 bytes of UTF-8
    await t.call('POST', '/api/display', { json: { text, durationMs: 5000 } });
    expect(sim.displayTexts).toEqual([text]);
  });

  it('reports a wrong pairing code as an auth error', async () => {
    const sim = new SimulatedVisionX();
    const t = transportFor(sim);
    await t.connect();
    t.setCredentials('ZZZZ2345EFGH6789JKLMNPQR');
    await expect(t.call('GET', '/api/status')).rejects.toMatchObject({ kind: 'auth' });
  });

  it('refuses Wi-Fi settings with a clear RequiresWifi error', async () => {
    const t = transportFor(new SimulatedVisionX());
    await expect(t.call('GET', '/api/network')).rejects.toMatchObject({ code: 'RequiresWifi', message: expect.stringMatching(/Wi-Fi settings need/) });
  });

  it('refuses glasses with another Bluetooth framing version, and disconnects', async () => {
    const old = new SimulatedVisionX();
    old.framing = null; // firmware before framing version 2
    await expect(transportFor(old).connect()).rejects.toMatchObject({ code: 'FramingMismatch', message: expect.stringMatching(/older VisionX firmware/) });
    expect(old.connected).toBe(false);
    expect(old.requests).toEqual([]);
    const other = new SimulatedVisionX();
    other.framing = 3;
    await expect(transportFor(other).connect()).rejects.toMatchObject({ code: 'FramingMismatch' });
  });

  it('checks the session info versions against the Info characteristic', async () => {
    const same = new SimulatedVisionX();
    const result = await transportFor(same).connect();
    expect(result.info).toMatchObject({ protocol: 1, framing: 2 });
    const before = new SimulatedVisionX();
    before.sessionInfo = { framing: undefined }; // firmware 1813081: framing on Info only
    await expect(transportFor(before).connect()).resolves.toMatchObject({ info: { protocol: 1 } });
    const inconsistent = new SimulatedVisionX();
    inconsistent.sessionInfo = { framing: 3 };
    await expect(transportFor(inconsistent).connect()).rejects.toMatchObject({ code: 'FramingMismatch', message: expect.stringMatching(/session information/) });
    expect(inconsistent.connected).toBe(false);
    const otherProtocol = new SimulatedVisionX();
    otherProtocol.sessionInfo = { protocol: 2 };
    await expect(transportFor(otherProtocol).connect()).rejects.toMatchObject({ code: 'ProtocolMismatch' });
    expect(otherProtocol.connected).toBe(false);
    expect(otherProtocol.requests.map((r) => r.op)).toEqual(['info']); // nothing after it
  });

  it('explains a cancelled chooser, a missing service and a failed pairing', async () => {
    await expect(transportFor(null, { cancel: true }).connect()).rejects.toMatchObject({ code: 'NoDeviceChosen' });
    const noService = new SimulatedVisionX();
    noService.hasService = false;
    await expect(transportFor(noService).connect()).rejects.toMatchObject({ code: 'NoVisionXService' });
    const pairing = new SimulatedVisionX();
    pairing.failPairing = true;
    await expect(transportFor(pairing).connect()).rejects.toMatchObject({ code: 'PairingFailed' });
    expect(pairing.connected).toBe(false);
  });

  it('delivers events and reconnects (re-authenticating) after a lost link', async () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout'] });
    const sim = new SimulatedVisionX();
    const t = transportFor(sim);
    await t.connect();
    t.setCredentials(CODE);
    await t.call('GET', '/api/status');
    const events: DeviceEvent[] = [];
    const states: LiveState[] = [];
    let resyncs = 0;
    const stream = t.openEvents({
      onEvent: (e) => events.push(e),
      onState: (s) => states.push(s),
      onAuthFailed: () => undefined,
      onResync: () => (resyncs += 1),
    });
    expect(states).toEqual(['live']);
    await t.call('POST', '/api/capture');
    expect(events.map((e) => e.event)).toContain('CAPTURE_COMPLETE');

    sim.dropLink();
    expect(states.at(-1)).toBe('retrying');
    await vi.advanceTimersByTimeAsync(1500);
    expect(states.at(-1)).toBe('live');
    expect(resyncs).toBe(1);
    expect(sim.authenticated).toBe(true);
    stream.close();
    await t.disconnect();
    expect(sim.connected).toBe(false);
  });

  it('pairs through ConnectionManager exactly like Wi-Fi', async () => {
    const sim = new SimulatedVisionX();
    const ble = transportFor(sim);
    const manager = new ConnectionManager({ transports: { wifi: new FakeTransport(), ble }, storage: memoryStorage(), preferences: memoryStorage(), visible: () => true });
    await manager.selectTransport('ble');
    await manager.connect('');
    expect(manager.getState().phase).toBe('needsPairing');
    expect(await manager.pair(CODE)).toBe(true);
    expect(manager.getState()).toMatchObject({ phase: 'connected', transport: 'ble', live: 'live' });
    await manager.showText('Hello over Bluetooth', 5000);
    expect(sim.displayTexts).toEqual(['Hello over Bluetooth']);
    await expect(manager.network()).rejects.toMatchObject({ code: 'RequiresWifi' });
    await expect(manager.backgroundState()).rejects.toMatchObject({ code: 'RequiresWifi' });
    await manager.disconnect();
    expect(sim.connected).toBe(false);
    manager.dispose();
  });
});

describe('BLETransport: failed and incomplete transfers, diagnostics (simulated device)', () => {
  afterEach(() => vi.useRealTimers());

  it('reports the Info characteristic, session versions and frame size in its diagnostics', async () => {
    const sim = new SimulatedVisionX();
    sim.mtu = 185;
    const t = transportFor(sim);
    await t.connect();
    t.setCredentials(CODE);
    await t.call('GET', '/api/status');
    const d = t.diagnostics();
    expect(d).toMatchObject({
      kind: 'ble',
      linked: true,
      deviceName: 'VisionX',
      gattInfo: { firmware: '1.3.0-dev', protocol: 1, framing: 2, mtu: 185 },
      sessionProtocol: 1,
      sessionFraming: 2,
      maxFrame: 182,
      timeouts: 0,
      framingErrorsFromDevice: 0,
    });
    expect(d.requestsSent).toBe(3); // info, auth, status
    expect(d.responsesOk).toBe(3);
    expect(JSON.stringify(d)).not.toContain(CODE); // never the pairing code
  });

  it('fails a request whose response never completes, then the next request works', async () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout'] });
    const sim = new SimulatedVisionX(); // MTU 23: the status response spans many frames
    const t = transportFor(sim);
    await t.connect();
    t.setCredentials(CODE);
    await t.call('GET', '/api/status');
    sim.truncateNextResponse = true;
    const lost = t.call('GET', '/api/status');
    const check = expect(lost).rejects.toMatchObject({ kind: 'timeout', code: 'BluetoothTimeout' });
    await vi.advanceTimersByTimeAsync(30_000);
    await check;
    expect(t.diagnostics().timeouts).toBe(1);
    const status = await t.call<{ apiVersion: number }>('GET', '/api/status');
    expect(status.apiVersion).toBe(1); // the next START replaced the unfinished message
  });

  it('fails the request in flight on the glasses’ FramingError, with a clear message', async () => {
    const sim = new SimulatedVisionX();
    const t = transportFor(sim);
    await t.connect();
    t.setCredentials(CODE);
    await t.call('GET', '/api/status');
    sim.framingErrorNext = true;
    await expect(t.call('POST', '/api/capture')).rejects.toMatchObject({ kind: 'device', code: 'FramingError', message: expect.stringMatching(/reassemble the Bluetooth request/) });
    expect(t.diagnostics().framingErrorsFromDevice).toBe(1);
    await expect(t.call('POST', '/api/capture')).resolves.toMatchObject({ photo: { id: 4 } });
  });

  it('refuses a continuation frame without its START and counts it', async () => {
    const sim = new SimulatedVisionX();
    const t = transportFor(sim);
    await t.connect();
    sim.sendOrphanFrame();
    expect(t.diagnostics().framesRefused).toEqual({ outOfSequence: 1 });
    t.setCredentials(CODE);
    await expect(t.call('GET', '/api/status')).resolves.toMatchObject({ apiVersion: 1 });
  });

  it('reports a wrong pairing code and the lockout with retryAfterS', async () => {
    const sim = new SimulatedVisionX();
    const t = transportFor(sim);
    await t.connect();
    t.setCredentials('ZZZZ2345EFGH6789JKLMNPQR');
    await expect(t.call('GET', '/api/status')).rejects.toMatchObject({ kind: 'auth', status: 401 });
    const real = sim as unknown as { answer: (req: Record<string, unknown>) => void };
    const original = real.answer.bind(sim);
    real.answer = (req) => {
      if (req.op !== 'auth') return original(req);
      (sim as unknown as { send: (o: unknown) => void }).send({ id: req.id, ok: false, status: 429, error: { code: 'TooManyAttempts', message: 'Too many attempts' }, retryAfterS: 60 });
    };
    await expect(t.call('GET', '/api/status')).rejects.toMatchObject({ kind: 'locked', retryAfterS: 60, message: expect.stringMatching(/60 s/) });
  });

  it('reports NotPaired when the glasses have no pairing code yet', async () => {
    const sim = new SimulatedVisionX();
    const t = transportFor(sim);
    await t.connect();
    t.setCredentials(CODE);
    const real = sim as unknown as { answer: (req: Record<string, unknown>) => void; send: (o: unknown) => void };
    real.answer = (req) => real.send({ id: req.id, ok: false, status: 503, error: { code: 'NotPaired', message: 'No pairing code' } });
    await expect(t.call('GET', '/api/status')).rejects.toMatchObject({ kind: 'notPaired' });
  });
});
