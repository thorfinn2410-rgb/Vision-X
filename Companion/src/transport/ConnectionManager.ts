// The connection to one VisionX: transport choice, pairing, status polling,
// the live event connection, and re-synchronisation after interruptions.
//
// The UI reads its state through subscribe()/getState() (React's
// useSyncExternalStore) and calls the device through the typed methods at
// the bottom, which all go through call() so an expired pairing code is
// noticed everywhere.
//
// The pairing code lives in memory and in sessionStorage (this tab only, so
// a reload stays paired). Disconnect, a rejected code or closing the tab
// clears it. It is never put in localStorage or a URL.

import { ApiError } from '../api/errors';
import type {
  DeviceEvent,
  DeviceInfo,
  DeviceStatus,
  DisplayTextResult,
  NetworkDetails,
  NetworkMode,
  PhotoInfo,
} from '../api/types';
import { LIMITS } from '../api/types';
import type { BackgroundSettingsChange, BackgroundState } from '../api/gateway';
import { checkPairingCode } from '../lib/pairing';
import type { WiFiTransport } from './WiFiTransport';
import type { CallOptions, DeviceTransport, EventStream, HttpMethod, LiveState, TransportDiagnostics, TransportKind } from './types';

export type Phase =
  | 'starting' // reading the gateway's current device after a page load
  | 'idle' // no device selected
  | 'connecting' // locating the device
  | 'needsPairing'
  | 'verifying' // checking a pairing code
  | 'connected';

export interface ConnectionState {
  transport: TransportKind;
  phase: Phase;
  address: string | null;
  suggestedAddress: string;
  info: DeviceInfo | null;
  status: DeviceStatus | null;
  /** Local time the last status arrived. */
  statusAt: number | null;
  /** The last status poll failed (the device may be unreachable). */
  statusError: ApiError | null;
  live: LiveState;
  liveRetryInMs: number | null;
  /** Connect or pairing problem to show the user. */
  error: ApiError | null;
  /** Pairing is locked out until this local time (429). */
  lockedUntil: number | null;
  /** Increments whenever lists must be reloaded (pairing, reconnect, page wake). */
  syncGeneration: number;
}

export interface ManagerOptions {
  transports: Record<TransportKind, DeviceTransport>;
  storage?: Pick<Storage, 'getItem' | 'setItem' | 'removeItem'> | null;
  /** localStorage for the last address (not secret). */
  preferences?: Pick<Storage, 'getItem' | 'setItem'> | null;
  pollMs?: number;
  pollFailMs?: number;
  now?: () => number;
  /** Whether the page is visible (polling pauses while hidden). */
  visible?: () => boolean;
}

const CODE_KEY = 'visionx.pairing';
const ADDRESS_KEY = 'visionx.lastAddress';
/** localStorage: "0" = do not remember the pairing on this computer (default: remember). */
export const REMEMBER_KEY = 'visionx.rememberPairing';

/** A transport that can ask the gateway for the pairing it remembers (WiFiTransport). */
interface RemembersPairing {
  rememberedPairing(): Promise<{ device: string; code: string } | null>;
}
function remembers(t: DeviceTransport): t is DeviceTransport & RemembersPairing {
  return typeof (t as Partial<RemembersPairing>).rememberedPairing === 'function';
}
const WAKE_RESYNC_MS = 5_000;

type EventListener = (event: DeviceEvent) => void;

export class ConnectionManager {
  private state: ConnectionState;
  private readonly listeners = new Set<() => void>();
  private readonly eventListeners = new Set<EventListener>();
  private readonly o: Required<Omit<ManagerOptions, 'storage' | 'preferences'>> & Pick<ManagerOptions, 'storage' | 'preferences'>;
  private startPromise: Promise<void> | null = null;
  private events: EventStream | null = null;
  private pollTimer: ReturnType<typeof setTimeout> | null = null;
  private polling = false;
  private hiddenAt: number | null = null;
  private refreshSoonTimer: ReturnType<typeof setTimeout> | null = null;

  constructor(options: ManagerOptions) {
    this.o = {
      pollMs: 3_000,
      pollFailMs: 10_000,
      now: () => Date.now(),
      visible: () => typeof document === 'undefined' || document.visibilityState === 'visible',
      ...options,
    };
    const lastAddress = this.o.preferences?.getItem(ADDRESS_KEY) ?? null;
    this.state = {
      transport: 'wifi',
      phase: 'starting',
      address: null,
      suggestedAddress: lastAddress || 'visionx.local',
      info: null,
      status: null,
      statusAt: null,
      statusError: null,
      live: 'off',
      liveRetryInMs: null,
      error: null,
      lockedUntil: null,
      syncGeneration: 0,
    };
  }

  // ---- store --------------------------------------------------------------

  subscribe = (listener: () => void): (() => void) => {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  };

  getState = (): ConnectionState => this.state;

  /** Device events from the live connection. */
  onEvent(listener: EventListener): () => void {
    this.eventListeners.add(listener);
    return () => this.eventListeners.delete(listener);
  }

  private set(patch: Partial<ConnectionState>): void {
    this.state = { ...this.state, ...patch };
    for (const listener of this.listeners) listener();
  }

  private get transport(): DeviceTransport {
    return this.o.transports[this.state.transport];
  }

  // ---- lifecycle ------------------------------------------------------------

  /** After a page load: reattach to the gateway's device, with this tab's code if it has one. */
  start(): Promise<void> {
    this.startPromise ??= this.restore();
    return this.startPromise;
  }

  private async restore(): Promise<void> {
    let current;
    try {
      current = await this.o.transports.wifi.current();
    } catch (err) {
      this.set({ phase: 'idle', error: err instanceof ApiError ? err : null });
      return;
    }
    const wifi = this.o.transports.wifi as DeviceTransport & { defaultAddress?: string };
    if (!this.o.preferences?.getItem(ADDRESS_KEY) && wifi.defaultAddress) {
      this.set({ suggestedAddress: wifi.defaultAddress });
    }
    let stored = current ? this.readStoredCode(current.address) : null;
    // No code in this tab: the gateway may remember the pairing (this
    // computer only), and connects to the remembered glasses if needed.
    if (!stored && remembers(wifi)) {
      const remembered = await wifi.rememberedPairing();
      if (remembered) {
        if (!current) {
          try {
            current = await wifi.current();
          } catch {
            current = null;
          }
        }
        if (current && current.address === remembered.device) stored = remembered.code;
      }
    }
    if (!current) {
      this.set({ phase: 'idle' });
      return;
    }
    this.set({ address: current.address, info: current.info });
    if (stored) await this.pair(stored, { silent: true });
    else this.set({ phase: 'needsPairing' });
  }

  /** Whether a manual pairing is remembered on this computer (Settings toggle; default on). */
  rememberPairing(): boolean {
    try {
      return this.o.preferences?.getItem(REMEMBER_KEY) !== '0';
    } catch {
      return true;
    }
  }

  setRememberPairing(on: boolean): void {
    try {
      this.o.preferences?.setItem(REMEMBER_KEY, on ? '1' : '0');
    } catch {
      /* preferences unavailable */
    }
  }

  async selectTransport(kind: TransportKind): Promise<void> {
    if (kind === this.state.transport) return;
    if (this.state.phase === 'connected' || this.state.phase === 'needsPairing') await this.disconnect();
    this.set({ transport: kind, error: null });
  }

  async connect(address: string): Promise<void> {
    const wanted = address.trim();
    this.stopSession();
    this.set({ phase: 'connecting', error: null, status: null, statusError: null, info: null });
    try {
      const result = await this.transport.connect(wanted);
      this.o.preferences?.setItem(ADDRESS_KEY, result.address);
      this.set({ address: result.address, suggestedAddress: result.address, info: result.info });
      if (!result.info.pairingCodeExists) {
        this.set({
          phase: 'needsPairing',
          error: new ApiError('notPaired', 'NotPaired', 'The glasses have no pairing code yet. Restart them; the code is created when their web server starts.'),
        });
        return;
      }
      const stored = this.readStoredCode(result.address);
      if (stored) await this.pair(stored, { silent: true });
      else this.set({ phase: 'needsPairing' });
    } catch (err) {
      this.set({ phase: 'idle', error: asApiError(err) });
    }
  }

  async pair(input: string, opts: { silent?: boolean } = {}): Promise<boolean> {
    const checked = checkPairingCode(input);
    if (!checked.ok) {
      this.set({ phase: 'needsPairing', error: new ApiError('auth', 'InvalidFormat', checked.message) });
      return false;
    }
    const lockedUntil = this.state.lockedUntil;
    if (lockedUntil && lockedUntil > this.o.now()) {
      this.set({ phase: 'needsPairing' });
      return false;
    }
    this.set({ phase: 'verifying', error: opts.silent ? this.state.error : null });
    this.transport.setCredentials(checked.code);
    try {
      const status = await this.transport.call<DeviceStatus>('GET', '/api/status');
      this.storeCode(checked.code);
      this.set({
        phase: 'connected',
        error: null,
        lockedUntil: null,
        status,
        statusAt: this.o.now(),
        statusError: null,
        syncGeneration: this.state.syncGeneration + 1,
      });
      this.openEvents();
      this.schedulePoll(this.pollInterval());
      // A code typed by the user: remember it on this computer (the gateway's
      // stored credential), unless the user turned that off in Settings.
      if (!opts.silent && this.state.transport === 'wifi' && this.rememberPairing()) {
        void this.setBackground(true).catch(() => {
          /* shown in Connection & AI Settings → Answers on the glasses */
        });
      }
      return true;
    } catch (err) {
      const e = asApiError(err);
      this.transport.setCredentials(null);
      this.clearStoredCode();
      if (e.kind === 'locked') {
        this.set({ phase: 'needsPairing', error: e, lockedUntil: this.o.now() + (e.retryAfterS ?? 30) * 1000 });
      } else if (e.kind === 'auth' || e.kind === 'notPaired') {
        this.set({ phase: 'needsPairing', error: opts.silent ? null : e });
      } else {
        this.set({ phase: 'needsPairing', error: e });
      }
      return false;
    }
  }

  async disconnect(): Promise<void> {
    this.stopSession();
    this.clearStoredCode();
    try {
      await this.transport.disconnect();
    } catch {
      /* the local state is cleared either way */
    }
    this.set({ phase: 'idle', info: null, status: null, statusAt: null, statusError: null, error: null, address: null });
  }

  /** Reconnect button: refresh everything now, re-locating the device if needed. */
  async reconnect(): Promise<void> {
    if (this.state.phase === 'connected') {
      this.events?.reconnectNow();
      await this.refreshStatus();
      this.set({ syncGeneration: this.state.syncGeneration + 1 });
      return;
    }
    if (this.state.address) await this.connect(this.state.address);
  }

  /** Browser hooks: page visibility, network and back/forward cache. */
  attachBrowserEvents(win: Window = window, doc: Document = document): () => void {
    const onVisibility = () => {
      if (doc.visibilityState === 'hidden') {
        this.hiddenAt = this.o.now();
        return;
      }
      const away = this.hiddenAt === null ? 0 : this.o.now() - this.hiddenAt;
      this.hiddenAt = null;
      this.wake(away >= WAKE_RESYNC_MS);
    };
    const onOnline = () => this.wake(true);
    const onPageShow = (e: PageTransitionEvent) => {
      if (e.persisted) this.wake(true);
    };
    doc.addEventListener('visibilitychange', onVisibility);
    win.addEventListener('online', onOnline);
    win.addEventListener('pageshow', onPageShow);
    return () => {
      doc.removeEventListener('visibilitychange', onVisibility);
      win.removeEventListener('online', onOnline);
      win.removeEventListener('pageshow', onPageShow);
    };
  }

  /** The page is visible again: the device kept working; catch up with it. */
  wake(resync: boolean): void {
    if (this.state.phase !== 'connected') return;
    this.events?.reconnectNow();
    void this.refreshStatus();
    if (resync) this.set({ syncGeneration: this.state.syncGeneration + 1 });
  }

  /** Page teardown. Listeners are kept: React re-subscribes them itself. */
  dispose(): void {
    if (this.events) this.events.close();
    this.events = null;
    if (this.pollTimer) clearTimeout(this.pollTimer);
    this.pollTimer = null;
  }

  // ---- status polling ---------------------------------------------------------

  /** How often the status is read while connected (the website sets it per section). */
  setPollMs(ms: number): void {
    const before = this.o.pollMs;
    this.o.pollMs = ms;
    // Sooner than the timer already set: read now (e.g. on opening Overview).
    if (ms < before && this.state.phase === 'connected' && this.pollTimer && !this.polling) void this.refreshStatus();
  }

  async refreshStatus(): Promise<DeviceStatus | null> {
    if (this.state.phase !== 'connected' || this.polling) return this.state.status;
    this.polling = true;
    try {
      const status = await this.call<DeviceStatus>('GET', '/api/status');
      this.set({ status, statusAt: this.o.now(), statusError: null });
      return status;
    } catch (err) {
      const e = asApiError(err);
      if (this.state.phase === 'connected') this.set({ statusError: e });
      return null;
    } finally {
      this.polling = false;
      if (this.state.phase === 'connected') this.schedulePoll(this.state.statusError ? this.o.pollFailMs : this.pollInterval());
    }
  }

  /** Bluetooth carries a full status in several notifications: poll it less often (events arrive anyway). */
  private pollInterval(): number {
    return this.state.transport === 'ble' ? Math.max(this.o.pollMs, 6_000) : this.o.pollMs;
  }

  private schedulePoll(delay: number): void {
    if (this.pollTimer) clearTimeout(this.pollTimer);
    this.pollTimer = setTimeout(() => {
      this.pollTimer = null;
      if (this.state.phase !== 'connected') return;
      if (!this.o.visible()) {
        this.schedulePoll(this.pollInterval()); // paused while hidden; wake() refreshes at once
        return;
      }
      void this.refreshStatus();
    }, delay);
  }

  /** A status refresh shortly after an event that changes it. */
  private refreshSoon(): void {
    if (this.refreshSoonTimer) return;
    this.refreshSoonTimer = setTimeout(() => {
      this.refreshSoonTimer = null;
      void this.refreshStatus();
    }, 300);
  }

  // ---- live events --------------------------------------------------------------

  private openEvents(): void {
    this.events?.close();
    this.events = this.transport.openEvents({
      onEvent: (event) => {
        if (STATUS_EVENTS.has(event.event)) this.refreshSoon();
        for (const listener of this.eventListeners) listener(event);
      },
      onState: (live, retryInMs) => this.set({ live, liveRetryInMs: retryInMs }),
      onAuthFailed: () => this.authLost(),
      onResync: () => {
        void this.refreshStatus();
        this.set({ syncGeneration: this.state.syncGeneration + 1 });
      },
    });
  }

  private stopSession(): void {
    this.events?.close();
    this.events = null;
    if (this.pollTimer) clearTimeout(this.pollTimer);
    if (this.refreshSoonTimer) clearTimeout(this.refreshSoonTimer);
    this.pollTimer = this.refreshSoonTimer = null;
    this.transport.setCredentials(null);
    this.set({ live: 'off', liveRetryInMs: null });
  }

  /** The device stopped accepting the code (e.g. `auth new` on the console). */
  private authLost(): void {
    if (this.state.phase !== 'connected' && this.state.phase !== 'verifying') return;
    this.stopSession();
    this.clearStoredCode();
    this.set({
      phase: 'needsPairing',
      error: new ApiError('auth', 'Unauthorized', 'The glasses no longer accept this pairing code (it may have been replaced with `auth new`). Enter the current code.'),
    });
  }

  // ---- storage ----------------------------------------------------------------------

  private readStoredCode(address: string): string | null {
    try {
      const raw = this.o.storage?.getItem(CODE_KEY);
      if (!raw) return null;
      const saved = JSON.parse(raw) as { address?: string; code?: string };
      return saved.address === address && typeof saved.code === 'string' ? saved.code : null;
    } catch {
      return null;
    }
  }

  private storeCode(code: string): void {
    try {
      this.o.storage?.setItem(CODE_KEY, JSON.stringify({ address: this.state.address, code }));
    } catch {
      /* storage unavailable: memory only */
    }
  }

  private clearStoredCode(): void {
    try {
      this.o.storage?.removeItem(CODE_KEY);
    } catch {
      /* ignore */
    }
  }

  // ---- device API ---------------------------------------------------------------------

  async call<T>(method: HttpMethod, path: string, options?: CallOptions): Promise<T> {
    try {
      return await this.transport.call<T>(method, path, options);
    } catch (err) {
      const e = asApiError(err);
      if (e.kind === 'auth' && this.state.phase === 'connected') this.authLost();
      throw e;
    }
  }

  capture() {
    // The firmware answers after the save (its own limit is 18 s).
    return this.call<{ photo: PhotoInfo }>('POST', '/api/capture', { timeoutMs: 22_000 });
  }

  startVideo(durationMs: number) {
    const ms = Math.round(Math.min(LIMITS.videoMaxMs, Math.max(LIMITS.videoMinMs, durationMs)));
    return this.call<{ recording: boolean; durationMs: number }>('POST', '/api/video/start', { json: { durationMs: ms }, timeoutMs: 12_000 });
  }

  stopVideo() {
    return this.call<unknown>('POST', '/api/video/stop');
  }

  showText(text: string, durationMs: number) {
    return this.call<DisplayTextResult>('POST', '/api/display', { json: { text, durationMs } });
  }

  clearDisplay() {
    return this.call<DisplayTextResult>('POST', '/api/display', { json: { text: '', durationMs: 0 } });
  }

  showBitmap(pages: Uint8Array, pageCount: number, durationMs: number) {
    if (pageCount < 1 || pageCount > LIMITS.bitmapPagesMax || pages.length !== pageCount * LIMITS.bitmapPageBytes) {
      return Promise.reject(new ApiError('device', 'InvalidArgument', 'The image pages do not have the size the glasses expect.'));
    }
    return this.call<{ ok: boolean; pages: number }>('POST', '/api/display/bitmap', {
      query: { pages: pageCount, durationMs },
      binary: pages,
    });
  }

  /** Link readouts of the current transport (Bluetooth), or null. */
  transportDiagnostics(): TransportDiagnostics | null {
    return this.transport.diagnostics?.() ?? null;
  }

  async network(): Promise<NetworkDetails> {
    const n = await this.call<NetworkDetails>('GET', '/api/network');
    // Lists are optional in the shape check: a missing list shows as empty.
    return { ...n, saved: Array.isArray(n.saved) ? n.saved : [], scan: n.scan && Array.isArray(n.scan.networks) ? n.scan : null };
  }

  setNetworkMode(mode: NetworkMode, slot?: number) {
    return this.call<unknown>('POST', '/api/network/mode', { json: mode === 'manual' ? { mode, slot } : { mode } });
  }

  scanNetworks() {
    return this.call<unknown>('POST', '/api/network/scan');
  }

  internetCheck() {
    return this.call<unknown>('POST', '/api/network/internet-check');
  }

  openSetupNetwork() {
    return this.call<unknown>('POST', '/api/network/setup');
  }

  // ---- background operation (the gateway; Wi-Fi only) ------------------------

  private wifiGateway(): WiFiTransport {
    if (this.state.transport !== 'wifi' || this.state.phase !== 'connected') {
      throw new ApiError('unsupported', 'RequiresWifi', 'Background operation runs in the website’s server and reaches the glasses over Wi-Fi. Connect over Wi-Fi to use it.');
    }
    return this.o.transports.wifi as WiFiTransport;
  }

  async backgroundState(): Promise<BackgroundState> {
    return this.gatewayCall(() => this.wifiGateway().gatewayAuthorized<BackgroundState>('GET', '/gateway/background'));
  }

  async setBackground(enabled: boolean): Promise<BackgroundState> {
    return this.gatewayCall(() => this.wifiGateway().gatewayAuthorized<BackgroundState>('POST', '/gateway/background', { enabled }));
  }

  async saveBackgroundSettings(settings: BackgroundSettingsChange): Promise<BackgroundState> {
    return this.gatewayCall(() => this.wifiGateway().gatewayAuthorized<BackgroundState>('POST', '/gateway/background/settings', settings));
  }

  /** This tab's pairing code as a header for the gateway's own routes (empty without one or over Bluetooth). */
  gatewayAuthHeader(): Record<string, string> {
    const wifi = this.o.transports.wifi as Partial<WiFiTransport>;
    return this.state.transport === 'wifi' && typeof wifi.authHeader === 'function' ? wifi.authHeader() : {};
  }

  private async gatewayCall<T>(run: () => Promise<T>): Promise<T> {
    try {
      return await run();
    } catch (err) {
      const e = asApiError(err);
      if (e.kind === 'auth' && this.state.phase === 'connected') this.authLost();
      throw e;
    }
  }
}

/** Events after which /api/status changes. */
const STATUS_EVENTS = new Set([
  'CAPTURE_COMPLETE',
  'CAPTURE_FAILED',
  'STORAGE_ERROR',
  'VIDEO_STARTED',
  'VIDEO_COMPLETE',
  'VIDEO_FAILED',
  'DISPLAY_UPDATE',
  'WIFI_CONNECTED',
  'WIFI_DISCONNECTED',
]);

function asApiError(err: unknown): ApiError {
  if (err instanceof ApiError) return err;
  return new ApiError('unreachable', 'Unknown', err instanceof Error ? err.message : 'Unknown error');
}
