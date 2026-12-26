// A scripted DeviceTransport for unit tests (no network, no device).

import { ApiError } from '../api/errors';
import type { BackgroundState } from '../api/gateway';
import type { DeviceEvent, DeviceInfo, DeviceStatus } from '../api/types';
import type { CallOptions, ConnectResult, DeviceTransport, EventHandlers, EventStream, HttpMethod } from '../transport/types';

export const INFO: DeviceInfo = { name: 'VisionX V1', apiVersion: 1, firmware: '1.2.0-dev', authRequired: true, pairingCodeExists: true };
export const CODE = 'ABCD2345EFGH6789JKLMNPQR';

export function makeStatus(patch: { state?: string; recording?: boolean; storageReady?: boolean } = {}): DeviceStatus {
  return {
    apiVersion: 1,
    device: {
      state: patch.state ?? 'Idle',
      uptimeMs: 65_000,
      firmware: '1.2.0-dev',
      fault: '',
      photosSaved: 3,
      captureFailures: 0,
      saveFailures: 0,
      requestsRejected: 0,
      lastPhotoId: 3,
      recording: { active: patch.recording ?? false, frames: 12, elapsedMs: 1500, durationMs: 10000 },
    },
    camera: { state: 'Ready', lastError: 'None', captureFailures: 0, sensorPid: 38 },
    storage: {
      state: patch.storageReady === false ? 'NotMounted' : 'Ready',
      lastResult: 'Ok',
      cardType: 'Sdhc',
      totalBytes: 32 * 1024 ** 3,
      freeBytes: 30 * 1024 ** 3,
      imageCount: 3,
      lastSavedName: 'IMG_000003.jpg',
      videoCount: 1,
    },
    display: { state: 'Ready', lastError: 'None', panelFound: true, address: 60, framesPresented: 4, renderFailures: 0, textPaged: false, imageShown: false, width: 128, height: 64 },
    network: {
      wifi: { state: 'StationConnected', connected: true, ssid: 'HomeNet', ipv4: '192.168.1.23', rssiDbm: -55, channel: 6, connectedForMs: 60000, reconnectCount: 0, lastError: 'None' },
      selection: { mode: 'automatic', manualSlot: null, policyState: 'Connected', savedCount: 1, currentSlot: 0, scanCount: 1, waitRemainingMs: 0 },
      gateway: { known: true, latencyMs: 9, lossPercent: 0, ageMs: 4000 },
      internet: { state: 'Unknown', ageMs: null },
      mdns: { active: true, hostname: 'visionx.local' },
      setup: { phase: 'Off', ssid: '' },
    },
    errors: { warnings: 0, errors: 0, criticals: 0, recent: [] },
  };
}

/** A protocol v2 status (firmware 1.5): diagnostics, OLED recovery and touch edge counters, with synthetic numbers. */
export function makeV2Status(): DeviceStatus {
  const s = makeStatus();
  return {
    ...s,
    apiVersion: 2,
    device: { ...s.device, firmware: '1.5.0' },
    display: { ...s.display, initFailures: 1, recoveryAttempts: 2, recoveries: 2, retryDelayMs: 0, answer: null },
    input: {
      touch: { state: 'Ready', lastError: 'None', polarityProvisional: false, gestures: 'tap,hold', edgesReplayed: 14, edgeOverflows: 3, droppedEvents: 0, rejectedGlitches: 5 },
      encoder: { position: 0, pressed: false },
    },
    diagnostics: {
      internalHeapFreeBytes: 151_552,
      internalHeapMinFreeBytes: 98_304,
      internalLargestFreeBlockBytes: 65_536,
      psramFreeBytes: 3_145_728,
      stackFreeBytes: { loop: 2_048, http: 1_536, ble: null },
      loopMaxMs: 412,
      loopStalls: 2,
      loopStallThresholdMs: 250,
      loopWatchdog: true,
    },
  };
}

export class FakeEvents implements EventStream {
  closed = false;
  reconnects = 0;
  constructor(public handlers: EventHandlers) {}
  close() {
    this.closed = true;
  }
  reconnectNow() {
    this.reconnects += 1;
  }
  emit(event: DeviceEvent) {
    this.handlers.onEvent(event);
  }
}

type Handler = (method: HttpMethod, path: string, options: CallOptions | undefined, code: string | null) => unknown;

export class FakeTransport implements DeviceTransport {
  readonly kind = 'wifi' as const;
  readonly label = 'Wi-Fi';
  code: string | null = null;
  attached: ConnectResult | null = null;
  calls: Array<{ method: HttpMethod; path: string; options?: CallOptions; code: string | null }> = [];
  events: FakeEvents[] = [];
  disconnected = 0;
  validCode = CODE;
  status: DeviceStatus = makeStatus();
  handler: Handler | null = null;

  async availability() {
    return { available: true, reason: null };
  }
  async current() {
    return this.attached;
  }
  async connect(address: string) {
    if (address === 'bad') throw new ApiError('unreachable', 'DeviceUnreachable', 'The glasses cannot be reached.');
    this.attached = { address, info: INFO };
    return this.attached;
  }
  async disconnect() {
    this.disconnected += 1;
    this.attached = null;
  }
  setCredentials(code: string | null) {
    this.code = code;
  }
  async call<T>(method: HttpMethod, path: string, options?: CallOptions): Promise<T> {
    this.calls.push({ method, path, options, code: this.code });
    if (this.handler) {
      const result = this.handler(method, path, options, this.code);
      if (result !== undefined) return result as T;
    }
    if (this.code !== this.validCode) throw new ApiError('auth', 'Unauthorized', 'The pairing code was not accepted.', 401);
    if (path === '/api/status') return this.status as T;
    if (path === '/api/photos') return { total: 0, before: null, limit: 12, more: false, photos: [] } as T;
    if (path === '/api/network') {
      return { mode: 'automatic', manualSlot: null, ...this.status.network, saved: [{ slot: 0, ssid: 'HomeNet', phoneHotspot: false, open: false, successes: 5, current: true, gateway: null, score: 70 }], scan: null } as T;
    }
    if (path === '/api/videos') return { total: 0, before: null, limit: 10, more: false, videos: [] } as T;
    return { ok: true } as T;
  }
  background = { enabled: false };
  backgroundPosts: unknown[] = [];
  /** WiFiTransport.gatewayAuthorized: the gateway's background endpoints. */
  async gatewayAuthorized<T>(method: HttpMethod, path: string, json?: unknown): Promise<T> {
    if (this.code !== this.validCode) throw new ApiError('auth', 'Unauthorized', 'The pairing code was not accepted.', 401);
    if (method === 'POST') this.backgroundPosts.push({ path, json });
    if (method === 'POST' && path === '/gateway/background') this.background.enabled = (json as { enabled: boolean }).enabled;
    return makeBackground(this.background.enabled) as T;
  }

  openEvents(handlers: EventHandlers): EventStream {
    const stream = new FakeEvents(handlers);
    this.events.push(stream);
    return stream;
  }
}

export function memoryStorage(): Storage {
  const map = new Map<string, string>();
  return {
    get length() {
      return map.size;
    },
    clear: () => map.clear(),
    getItem: (k) => map.get(k) ?? null,
    key: (i) => [...map.keys()][i] ?? null,
    removeItem: (k) => void map.delete(k),
    setItem: (k, v) => void map.set(k, String(v)),
  };
}

export function makeBackground(enabled: boolean): BackgroundState {
  const now = Date.now();
  return {
    serverTime: now,
    background: { enabled, device: enabled ? '192.168.1.23' : null },
    gateway: { access: 'lan', https: false, uptimeMs: 120_000 },
    events: { state: 'live', since: now - 60_000, paired: true, browsers: 1, lastLiveAt: now - 60_000, lastEventAt: now - 5_000, reconnects: 1, lastError: null, recentEvents: [] },
    processor: { enabled: true, aiConfigured: true, running: null, waiting: 0, lastJob: null },
    settings: { autoAnswer: true, displayMs: 30_000, activePromptId: 'describe', activePromptName: 'Describe the scene' },
    ai: { configured: true, provider: 'gemini', model: 'gemini-4-hydrogen' },
  };
}
