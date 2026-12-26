import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { CODE, FakeTransport, makeStatus, memoryStorage } from '../test/fakeTransport';
import { ApiError } from '../api/errors';
import { ConnectionManager, REMEMBER_KEY } from './ConnectionManager';
import { backoffDelay, EventSocket, GATEWAY_CLOSE } from './EventSocket';
import type { EventHandlers, LiveState } from './types';

// ---- EventSocket with a fake WebSocket -----------------------------------

class FakeSocket {
  static OPEN = 1;
  readyState = 0;
  sent: string[] = [];
  onopen: (() => void) | null = null;
  onmessage: ((e: { data: string }) => void) | null = null;
  onclose: ((e: { code: number }) => void) | null = null;
  onerror: (() => void) | null = null;
  send(text: string) {
    this.sent.push(text);
  }
  close(code = 1000) {
    this.readyState = 3;
    this.onclose?.({ code });
  }
  open() {
    this.readyState = 1;
    this.onopen?.();
  }
  receive(obj: unknown) {
    this.onmessage?.({ data: JSON.stringify(obj) });
  }
}

function socketHarness() {
  const sockets: FakeSocket[] = [];
  const states: Array<[LiveState, number | null]> = [];
  const events: string[] = [];
  const counters = { authFailed: 0, resync: 0 };
  const handlers: EventHandlers = {
    onEvent: (e) => events.push(e.event),
    onState: (s, r) => states.push([s, r]),
    onAuthFailed: () => (counters.authFailed += 1),
    onResync: () => (counters.resync += 1),
  };
  const es = new EventSocket({
    url: 'ws://test/device/ws',
    token: () => CODE,
    handlers,
    random: () => 0.5,
    createSocket: () => {
      const s = new FakeSocket();
      sockets.push(s);
      return s as unknown as WebSocket;
    },
  });
  return { es, sockets, states, events, counters };
}

describe('EventSocket', () => {
  beforeEach(() => {
    vi.useFakeTimers();
    vi.stubGlobal('WebSocket', { OPEN: 1, CONNECTING: 0 });
  });
  afterEach(() => {
    vi.useRealTimers();
    vi.unstubAllGlobals();
  });

  it('sends the firmware auth message first and goes live on DEVICE_CONNECTED', () => {
    const h = socketHarness();
    h.sockets[0].open();
    expect(JSON.parse(h.sockets[0].sent[0])).toEqual({ type: 'auth', token: CODE });
    h.sockets[0].receive({ event: 'DEVICE_CONNECTED', apiVersion: 1 });
    expect(h.states.at(-1)?.[0]).toBe('live');
    h.sockets[0].receive({ event: 'CAPTURE_COMPLETE', photo: { id: 4 } });
    expect(h.events).toEqual(['DEVICE_CONNECTED', 'CAPTURE_COMPLETE']);
  });

  it('sends "ping" as heartbeat and replaces a silent socket', () => {
    const h = socketHarness();
    h.sockets[0].open();
    h.sockets[0].receive({ event: 'DEVICE_CONNECTED' });
    vi.advanceTimersByTime(15_000);
    expect(h.sockets[0].sent).toContain('ping');
    vi.advanceTimersByTime(15_000); // 30 s without any message
    expect(h.states.at(-1)?.[0]).toBe('retrying');
  });

  it('reconnects with exponential back-off and asks for a resync after a drop', () => {
    const h = socketHarness();
    h.sockets[0].open();
    h.sockets[0].receive({ event: 'DEVICE_CONNECTED' });
    h.sockets[0].close(1006);
    expect(h.states.at(-1)).toEqual(['retrying', 1000]);
    vi.advanceTimersByTime(1000);
    expect(h.sockets).toHaveLength(2);
    h.sockets[1].close(GATEWAY_CLOSE.unreachable);
    expect(h.states.at(-1)).toEqual(['retrying', 2000]);
    vi.advanceTimersByTime(2000);
    h.sockets[2].open();
    h.sockets[2].receive({ event: 'DEVICE_CONNECTED' });
    expect(h.counters.resync).toBe(1);
  });

  it('stops on AUTH_FAILED and does not retry', () => {
    const h = socketHarness();
    h.sockets[0].open();
    h.sockets[0].receive({ event: 'AUTH_FAILED' });
    h.sockets[0].close(GATEWAY_CLOSE.deviceClosed);
    vi.advanceTimersByTime(60_000);
    expect(h.counters.authFailed).toBe(1);
    expect(h.sockets).toHaveLength(1);
  });

  it('stops when the gateway is disconnected', () => {
    const h = socketHarness();
    h.sockets[0].open();
    h.sockets[0].close(GATEWAY_CLOSE.gatewayDisconnected);
    vi.advanceTimersByTime(60_000);
    expect(h.sockets).toHaveLength(1);
    expect(h.states.at(-1)?.[0]).toBe('off');
  });

  it('caps the back-off at 30 s with jitter', () => {
    expect(backoffDelay(0, 30_000, () => 0.5)).toBe(1000);
    expect(backoffDelay(10, 30_000, () => 0.5)).toBe(30_000);
    expect(backoffDelay(10, 30_000, () => 1)).toBe(36_000);
    expect(backoffDelay(10, 30_000, () => 0)).toBe(24_000);
  });
});

// ---- ConnectionManager with a fake transport -------------------------------

function managerHarness(opts: { stored?: boolean; attached?: boolean } = {}) {
  const wifi = new FakeTransport();
  const ble = new FakeTransport();
  const storage = memoryStorage();
  if (opts.attached) wifi.attached = { address: '192.168.1.23', info: { name: 'VisionX V1', apiVersion: 1, firmware: '1.2.0-dev', authRequired: true, pairingCodeExists: true } };
  if (opts.stored) storage.setItem('visionx.pairing', JSON.stringify({ address: '192.168.1.23', code: CODE }));
  const manager = new ConnectionManager({ transports: { wifi, ble }, storage, preferences: memoryStorage(), visible: () => true });
  return { manager, wifi, storage };
}

describe('ConnectionManager', () => {
  beforeEach(() => vi.useFakeTimers());
  afterEach(() => vi.useRealTimers());

  it('reattaches after a page load with this tab’s stored code', async () => {
    const { manager, wifi } = managerHarness({ stored: true, attached: true });
    await manager.start();
    const s = manager.getState();
    expect(s.phase).toBe('connected');
    expect(s.status?.device.state).toBe('Idle');
    expect(wifi.events).toHaveLength(1);
  });

  it('asks for pairing when the tab has no code', async () => {
    const { manager } = managerHarness({ attached: true });
    await manager.start();
    expect(manager.getState().phase).toBe('needsPairing');
  });

  it('pairs, stores the code for this tab only, and bumps the sync generation', async () => {
    const { manager, wifi, storage } = managerHarness();
    await manager.start();
    await manager.connect('192.168.1.23');
    expect(manager.getState().phase).toBe('needsPairing');
    expect(await manager.pair('abcd-2345-efgh-6789-jklm-npqr')).toBe(true);
    const s = manager.getState();
    expect(s.phase).toBe('connected');
    expect(s.syncGeneration).toBe(1);
    expect(wifi.calls.at(-1)?.code).toBe(CODE);
    expect(JSON.parse(storage.getItem('visionx.pairing') ?? '{}')).toEqual({ address: '192.168.1.23', code: CODE });
  });

  it('reports a wrong code and keeps nothing', async () => {
    const { manager, storage } = managerHarness();
    await manager.connect('192.168.1.23');
    expect(await manager.pair('ZZZZ2345EFGH6789JKLMNPQR')).toBe(false);
    const s = manager.getState();
    expect(s.phase).toBe('needsPairing');
    expect(s.error?.kind).toBe('auth');
    expect(storage.getItem('visionx.pairing')).toBeNull();
  });

  it('locks pairing after 429 until Retry-After', async () => {
    const { manager, wifi } = managerHarness();
    await manager.connect('192.168.1.23');
    wifi.handler = () => {
      throw new ApiError('locked', 'TooManyAttempts', 'locked', 429, 30);
    };
    await manager.pair(CODE);
    expect(manager.getState().lockedUntil).toBeGreaterThan(Date.now());
    const before = wifi.calls.length;
    await manager.pair(CODE);
    expect(wifi.calls.length).toBe(before); // no attempt while locked
  });

  it('reports a device that stopped answering, then recovers', async () => {
    const { manager, wifi } = managerHarness();
    await manager.connect('192.168.1.23');
    await manager.pair(CODE);
    wifi.handler = () => {
      throw new ApiError('unreachable', 'DeviceUnreachable', 'The glasses cannot be reached.', 502);
    };
    await manager.refreshStatus();
    expect(manager.getState().statusError?.kind).toBe('unreachable');
    expect(manager.getState().phase).toBe('connected');
    wifi.handler = null;
    await manager.refreshStatus();
    expect(manager.getState().statusError).toBeNull();
  });

  it('returns to pairing when the device stops accepting the code', async () => {
    const { manager, wifi, storage } = managerHarness();
    await manager.connect('192.168.1.23');
    await manager.pair(CODE);
    wifi.validCode = 'NEWCODE2345EFGH6789JKLMN';
    await expect(manager.capture()).rejects.toMatchObject({ kind: 'auth' });
    expect(manager.getState().phase).toBe('needsPairing');
    expect(storage.getItem('visionx.pairing')).toBeNull();
    expect(wifi.events[0].closed).toBe(true);
  });

  it('refreshes status after events and resyncs when the event socket comes back', async () => {
    const { manager, wifi } = managerHarness();
    await manager.connect('192.168.1.23');
    await manager.pair(CODE);
    const before = wifi.calls.length;
    wifi.events[0].emit({ event: 'CAPTURE_COMPLETE', photo: { id: 4 } });
    await vi.advanceTimersByTimeAsync(400);
    expect(wifi.calls.length).toBe(before + 1);
    const gen = manager.getState().syncGeneration;
    wifi.events[0].handlers.onResync();
    expect(manager.getState().syncGeneration).toBe(gen + 1);
  });

  it('catches up when the page becomes visible again', async () => {
    const { manager, wifi } = managerHarness();
    await manager.connect('192.168.1.23');
    await manager.pair(CODE);
    const gen = manager.getState().syncGeneration;
    manager.wake(true);
    expect(wifi.events[0].reconnects).toBe(1);
    expect(manager.getState().syncGeneration).toBe(gen + 1);
  });

  it('disconnect forgets the code and tells the gateway', async () => {
    const { manager, wifi, storage } = managerHarness();
    await manager.connect('192.168.1.23');
    await manager.pair(CODE);
    await manager.disconnect();
    expect(manager.getState().phase).toBe('idle');
    expect(storage.getItem('visionx.pairing')).toBeNull();
    expect(wifi.disconnected).toBe(1);
    expect(wifi.code).toBeNull();
  });

  it('reports an unreachable address', async () => {
    const { manager } = managerHarness();
    await manager.connect('bad');
    expect(manager.getState().phase).toBe('idle');
    expect(manager.getState().error?.kind).toBe('unreachable');
  });

  it('rejects bitmap uploads of the wrong size before sending', async () => {
    const { manager, wifi } = managerHarness();
    await manager.connect('192.168.1.23');
    await manager.pair(CODE);
    await expect(manager.showBitmap(new Uint8Array(1000), 1, 0)).rejects.toThrow();
    await manager.showBitmap(new Uint8Array(2048), 2, 5000);
    expect(wifi.calls.at(-1)).toMatchObject({ path: '/api/display/bitmap', options: { query: { pages: 2, durationMs: 5000 } } });
  });

  it('clamps video length to the firmware range', async () => {
    const { manager, wifi } = managerHarness();
    await manager.connect('192.168.1.23');
    await manager.pair(CODE);
    wifi.status = makeStatus();
    await manager.startVideo(90_000);
    expect(wifi.calls.at(-1)?.options?.json).toEqual({ durationMs: 30_000 });
  });
});

// ---- Remembered pairing (POST /gateway/pairing/restore), MOCKED transport ----

/** A FakeTransport whose (mocked) gateway remembers a pairing, like WiFiTransport.rememberedPairing(). */
class RememberingTransport extends FakeTransport {
  remembered: { device: string; code: string } | null = { device: '192.168.1.23', code: CODE };
  restoreCalls = 0;
  async rememberedPairing() {
    this.restoreCalls += 1;
    // The gateway connects to the remembered glasses when none is selected.
    if (this.remembered && !this.attached) this.attached = { address: this.remembered.device, info: { name: 'VisionX V1', apiVersion: 1, firmware: '1.4.0', authRequired: true, pairingCodeExists: true } };
    return this.remembered;
  }
}

describe('ConnectionManager: remembered pairing', () => {
  beforeEach(() => vi.useFakeTimers());
  afterEach(() => vi.useRealTimers());

  function harness(opts: { remembered?: boolean; stored?: boolean; prefs?: Storage } = {}) {
    const wifi = new RememberingTransport();
    if (opts.remembered === false) wifi.remembered = null;
    const storage = memoryStorage();
    if (opts.stored) {
      wifi.attached = { address: '192.168.1.23', info: { name: 'VisionX V1', apiVersion: 1, firmware: '1.4.0', authRequired: true, pairingCodeExists: true } };
      storage.setItem('visionx.pairing', JSON.stringify({ address: '192.168.1.23', code: CODE }));
    }
    const preferences = opts.prefs ?? memoryStorage();
    const manager = new ConnectionManager({ transports: { wifi, ble: new FakeTransport() }, storage, preferences, visible: () => true });
    return { manager, wifi, storage, preferences };
  }

  it('reconnects without asking when the tab has no code but the gateway remembers one', async () => {
    const { manager, wifi, storage } = harness();
    await manager.start();
    expect(wifi.restoreCalls).toBe(1);
    expect(manager.getState()).toMatchObject({ phase: 'connected', address: '192.168.1.23' });
    expect(wifi.calls.at(-1)?.code).toBe(CODE); // the existing pairing path verified it
    expect(JSON.parse(storage.getItem('visionx.pairing') ?? '{}')).toEqual({ address: '192.168.1.23', code: CODE });
    expect(wifi.backgroundPosts).toEqual([]); // a silent restore does not re-post background mode
  });

  it('does not ask the gateway when this tab already has a code', async () => {
    const { manager, wifi } = harness({ stored: true });
    await manager.start();
    expect(wifi.restoreCalls).toBe(0);
    expect(manager.getState().phase).toBe('connected');
  });

  it('falls back to idle when nothing is remembered, and to pairing when the remembered code is refused', async () => {
    const a = harness({ remembered: false });
    await a.manager.start();
    expect(a.manager.getState().phase).toBe('idle');

    const b = harness();
    b.wifi.validCode = 'ZZZZ2345EFGH6789JKLMNPQR';
    await b.manager.start();
    expect(b.manager.getState().phase).toBe('needsPairing');
    expect(b.storage.getItem('visionx.pairing')).toBeNull();
  });

  it('remembers a manual Wi-Fi pairing on this computer unless turned off', async () => {
    const on = harness({ remembered: false });
    await on.manager.start();
    await on.manager.connect('192.168.1.23');
    expect(await on.manager.pair(CODE)).toBe(true);
    await vi.runOnlyPendingTimersAsync();
    expect(on.wifi.backgroundPosts).toEqual([{ path: '/gateway/background', json: { enabled: true } }]);

    const prefs = memoryStorage();
    prefs.setItem(REMEMBER_KEY, '0');
    const off = harness({ remembered: false, prefs });
    expect(off.manager.rememberPairing()).toBe(false);
    await off.manager.start();
    await off.manager.connect('192.168.1.23');
    expect(await off.manager.pair(CODE)).toBe(true);
    await vi.runOnlyPendingTimersAsync();
    expect(off.wifi.backgroundPosts).toEqual([]);
    off.manager.setRememberPairing(true);
    expect(prefs.getItem(REMEMBER_KEY)).toBe('1');
  });
});
