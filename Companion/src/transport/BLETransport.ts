// Bluetooth LE: Web Bluetooth to the firmware's GATT service (VisionX
// firmware 1.3.0-dev, lib/BleLink; BLE_FIRMWARE_INTEGRATION.md).
//
// Same interface as WiFiTransport, so ConnectionManager and the UI treat both
// alike. Bluetooth carries status, events, capture, OLED text, video
// start/stop and the photo list. Photo and video files, OLED image pages and
// Wi-Fi settings need Wi-Fi: those calls fail with kind 'unsupported' and
// code 'RequiresWifi', and the UI offers to switch.
//
// Security: the request and response characteristics require an encrypted,
// MITM-protected link, so the operating system pairs on first use (the
// glasses show a 6-digit passkey on the OLED). Then the website sends the
// pairing code ({"op":"auth"}) as over Wi-Fi.

import { ApiError, apiErrorFrom } from '../api/errors';
import type { DeviceEvent, DeviceInfo } from '../api/types';
import { buildFrames, FRAME_VERSION, maxFrameForMtu, Reassembler } from './ble/framing';
import type { Availability, BleLinkDiagnostics, CallOptions, ConnectResult, DeviceTransport, EventHandlers, EventStream, HttpMethod } from './types';

export const BLE_UUIDS = {
  service: '06dacb59-9c74-4e1e-b56a-25455179ed5a',
  info: '12eeae5a-9ed6-46d0-8c43-e27e7eb1910b',
  request: 'd49d89fc-1f3e-4322-8cdc-8bd157ad8102',
  response: '01e1018a-01f9-42dd-815a-d7e837ef3c17',
} as const;

export const PROTOCOL_VERSION = 1;

// ---- the parts of Web Bluetooth used here (not in TypeScript's DOM lib) ----

export interface BleCharacteristic extends EventTarget {
  value?: DataView | null;
  readValue(): Promise<DataView>;
  writeValueWithResponse?(value: BufferSource): Promise<void>;
  writeValue(value: BufferSource): Promise<void>;
  startNotifications(): Promise<BleCharacteristic>;
  stopNotifications(): Promise<BleCharacteristic>;
}
export interface BleService {
  getCharacteristic(uuid: string): Promise<BleCharacteristic>;
}
export interface BleGattServer {
  connected: boolean;
  connect(): Promise<BleGattServer>;
  disconnect(): void;
  getPrimaryService(uuid: string): Promise<BleService>;
}
export interface BleDevice extends EventTarget {
  id: string;
  name?: string;
  gatt?: BleGattServer;
}
export interface BleApi {
  getAvailability?(): Promise<boolean>;
  requestDevice(options: { filters: Array<{ services: string[] }>; optionalServices?: string[] }): Promise<BleDevice>;
}

/** Web Bluetooth support in this browser, independent of the device. */
export async function browserBluetoothSupport(nav: Navigator = navigator, secure = window.isSecureContext): Promise<{ supported: boolean; reason: string | null }> {
  const bluetooth = (nav as Navigator & { bluetooth?: BleApi }).bluetooth;
  if (!bluetooth) {
    return {
      supported: false,
      reason: 'This browser has no Web Bluetooth. Chrome and Edge on desktop and Android support it; Safari, all iPhone/iPad browsers and Firefox do not. Use Wi-Fi.',
    };
  }
  if (!secure) {
    return {
      supported: false,
      reason: 'Web Bluetooth needs a secure page: open the website via http://localhost on this computer, or via https:// on a phone (README: HTTPS).',
    };
  }
  try {
    if (bluetooth.getAvailability && !(await bluetooth.getAvailability())) {
      return { supported: false, reason: 'This device has no Bluetooth adapter, or Bluetooth is turned off.' };
    }
  } catch {
    /* getAvailability is optional */
  }
  return { supported: true, reason: null };
}

const FEATURES: Array<[RegExp, string]> = [
  [/^\/api\/photos\/\d+$/, 'Photo files'],
  [/^\/api\/videos/, 'Videos'],
  [/^\/api\/display\/bitmap$/, 'Image pages on the OLED'],
  [/^\/api\/network/, 'Wi-Fi settings'],
];

export function requiresWifi(path: string): ApiError {
  const feature = FEATURES.find(([re]) => re.test(path))?.[1] ?? 'This function';
  return new ApiError('unsupported', 'RequiresWifi', `${feature} need${feature.endsWith('s') ? '' : 's'} the Wi-Fi connection: Bluetooth carries status, capture, OLED text and video control only.`);
}

/** Maps a website call to a Bluetooth operation, or null when it needs Wi-Fi. */
export function operationFor(method: HttpMethod, path: string, options: CallOptions = {}): { body: Record<string, unknown>; timeoutMs: number } | null {
  const json = (options.json ?? {}) as Record<string, unknown>;
  const route = `${method} ${path}`;
  switch (route) {
    case 'GET /api/info':
      return { body: { op: 'info' }, timeoutMs: 8000 };
    case 'GET /api/status':
      return { body: { op: 'status' }, timeoutMs: 12_000 };
    case 'POST /api/capture':
      return { body: { op: 'capture' }, timeoutMs: 25_000 };
    case 'POST /api/display':
      return { body: { op: 'display', text: json.text, durationMs: json.durationMs }, timeoutMs: 12_000 };
    case 'POST /api/video/start':
      return { body: { op: 'videoStart', durationMs: json.durationMs }, timeoutMs: 12_000 };
    case 'POST /api/video/stop':
      return { body: { op: 'videoStop' }, timeoutMs: 12_000 };
    case 'GET /api/photos':
      return { body: { op: 'photos', before: options.query?.before, limit: Math.min(10, options.query?.limit ?? 10) }, timeoutMs: 12_000 };
    default:
      return null;
  }
}

/** Words for the browser's DOMExceptions. */
export function describeBluetoothError(err: unknown, during: 'choose' | 'connect' | 'request'): ApiError {
  if (err instanceof ApiError) return err;
  const name = err instanceof DOMException || err instanceof Error ? err.name : '';
  if (during === 'choose' && name === 'NotFoundError') {
    return new ApiError('bluetooth', 'NoDeviceChosen', 'No VisionX was chosen. Check that the glasses are on, nearby, and run firmware 1.3 or newer, then try again.');
  }
  if (name === 'SecurityError' || name === 'NotAllowedError') {
    return during === 'choose'
      ? new ApiError('bluetooth', 'BluetoothBlocked', 'The browser did not allow Bluetooth here (permission denied, or the page is not secure).')
      : new ApiError('bluetooth', 'PairingFailed', 'Bluetooth pairing failed or was cancelled. When the system asks, enter the 6-digit code shown on the glasses’ OLED.');
  }
  if (during === 'connect' && name === 'NotFoundError') {
    return new ApiError('bluetooth', 'NoVisionXService', 'This device has no VisionX Bluetooth service. Install VisionX firmware 1.3 or newer.');
  }
  if (name === 'NetworkError' || name === 'NotSupportedError' || name === 'InvalidStateError') {
    return new ApiError(
      'bluetooth',
      'BluetoothFailed',
      during === 'request'
        ? 'The Bluetooth request failed. If the system asked for a code, enter the 6-digit code from the glasses’ OLED; otherwise move closer and reconnect.'
        : 'The Bluetooth connection failed. Move closer to the glasses and try again.',
    );
  }
  return new ApiError('bluetooth', 'BluetoothFailed', err instanceof Error ? err.message : 'Bluetooth failed.');
}

interface Pending {
  resolve(result: unknown): void;
  reject(err: ApiError): void;
  timer: ReturnType<typeof setTimeout>;
}

type LinkStats = Omit<BleLinkDiagnostics, 'kind' | 'linked' | 'deviceName' | 'maxFrame'>;

function newLinkStats(): LinkStats {
  return {
    gattInfo: null,
    sessionProtocol: null,
    sessionFraming: null,
    requestsSent: 0,
    framesSent: 0,
    responsesOk: 0,
    responsesFailed: 0,
    timeouts: 0,
    framingErrorsFromDevice: 0,
    framesReceived: 0,
    messagesReceived: 0,
    framesRefused: {},
    linkLosses: 0,
  };
}

interface Link {
  device: BleDevice;
  server: BleGattServer;
  request: BleCharacteristic;
  response: BleCharacteristic;
  info: BleCharacteristic;
  maxFrame: number;
  onValue: (e: Event) => void;
}

const encoder = new TextEncoder();
const decoder = new TextDecoder();

/**
 * The session's info response repeats the two versions of the Info
 * characteristic (firmware: writeBleVersionFields), as separate fields:
 * "protocol" (the JSON requests) and "framing" (VXB2). The framing was already
 * checked on the characteristic before this request; a different value here
 * means inconsistent firmware, so the connection is not used. Firmware 1813081
 * did not include "framing" in this response; its absence is accepted.
 */
function checkSessionVersions(info: { protocol?: unknown; framing?: unknown }): void {
  if (info.protocol !== undefined && info.protocol !== PROTOCOL_VERSION) {
    throw new ApiError(
      'bluetooth',
      'ProtocolMismatch',
      `The glasses use Bluetooth request protocol ${String(info.protocol)}, this website version ${PROTOCOL_VERSION}. Update the firmware or the website so they match.`,
    );
  }
  if (info.framing !== undefined && info.framing !== FRAME_VERSION) {
    throw new ApiError(
      'bluetooth',
      'FramingMismatch',
      `The glasses report Bluetooth framing version ${String(info.framing)} in their session information, but ${FRAME_VERSION} on the Info characteristic. Update the firmware.`,
    );
  }
}

export class BLETransport implements DeviceTransport {
  readonly kind = 'ble' as const;
  readonly label = 'Bluetooth';
  private device: BleDevice | null = null;
  private link: Link | null = null;
  private code: string | null = null;
  private authenticated = false;
  private nextId = 1;
  private counter = 0;
  private pending = new Map<number, Pending>();
  private reassembler = new Reassembler(16 * 1024);
  private chain: Promise<unknown> = Promise.resolve();
  private stream: BleEventStream | null = null;
  private readonly onDisconnected = () => this.linkLost();
  private stats = newLinkStats();

  constructor(
    private readonly nav: () => Navigator = () => navigator,
    private readonly secure: () => boolean = () => window.isSecureContext,
  ) {}

  private get api(): BleApi | undefined {
    return (this.nav() as Navigator & { bluetooth?: BleApi }).bluetooth;
  }

  async availability(): Promise<Availability> {
    const browser = await browserBluetoothSupport(this.nav(), this.secure());
    return { available: browser.supported, reason: browser.reason, browserSupport: browser.supported };
  }

  async current(): Promise<ConnectResult | null> {
    return null; // the browser needs a click on Connect to choose a device
  }

  /** Opens the browser's device chooser, connects and reads the device information. */
  async connect(): Promise<ConnectResult> {
    const support = await browserBluetoothSupport(this.nav(), this.secure());
    const api = this.api;
    if (!support.supported || !api) throw new ApiError('unsupported', 'NoWebBluetooth', support.reason ?? 'Web Bluetooth is not available.');
    let device: BleDevice;
    try {
      device = await api.requestDevice({ filters: [{ services: [BLE_UUIDS.service] }], optionalServices: [BLE_UUIDS.service] });
    } catch (err) {
      throw describeBluetoothError(err, 'choose');
    }
    await this.disconnect();
    this.device = device;
    this.stats = newLinkStats();
    device.addEventListener('gattserverdisconnected', this.onDisconnected);
    await this.attach();
    const info = (await this.send({ op: 'info' }, 10_000)) as DeviceInfo & { protocol?: unknown; framing?: unknown };
    this.stats.sessionProtocol = typeof info.protocol === 'number' ? info.protocol : null;
    this.stats.sessionFraming = typeof info.framing === 'number' ? info.framing : null;
    try {
      checkSessionVersions(info);
    } catch (err) {
      await this.disconnect();
      throw err;
    }
    return { address: device.name ? `${device.name} (Bluetooth)` : 'VisionX (Bluetooth)', info };
  }

  /** GATT connection, characteristics, notifications. */
  private async attach(): Promise<void> {
    const device = this.device;
    if (!device?.gatt) throw new ApiError('bluetooth', 'BluetoothFailed', 'This Bluetooth device cannot be connected.');
    let link: Link;
    try {
      const server = await device.gatt.connect();
      const service = await server.getPrimaryService(BLE_UUIDS.service);
      const [info, request, response] = await Promise.all([
        service.getCharacteristic(BLE_UUIDS.info),
        service.getCharacteristic(BLE_UUIDS.request),
        service.getCharacteristic(BLE_UUIDS.response),
      ]);
      link = { device, server, info, request, response, maxFrame: 20, onValue: (e: Event) => this.onNotification(e) };
      response.addEventListener('characteristicvaluechanged', link.onValue);
      // Enabling notifications is the first encrypted access: the operating
      // system pairs here (passkey on the glasses' OLED).
      await response.startNotifications();
    } catch (err) {
      try {
        device.gatt.disconnect();
      } catch {
        /* already down */
      }
      throw describeBluetoothError(err, 'connect');
    }
    this.link = link;
    this.reassembler.reset();
    this.authenticated = false;
    try {
      await this.readInfo(link);
    } catch (err) {
      this.detach();
      try {
        device.gatt.disconnect();
      } catch {
        /* already down */
      }
      throw err;
    }
  }

  /**
   * Framing version and frame size from the device's Info characteristic.
   * Frames of another framing version would be refused by the glasses (and
   * theirs by this page), so a mismatch ends the connection with an error.
   */
  private async readInfo(link: Link): Promise<void> {
    let info: { mtu?: unknown; framing?: unknown; protocol?: unknown; firmware?: unknown };
    try {
      info = JSON.parse(decoder.decode(await link.info.readValue())) as typeof info;
    } catch {
      throw new ApiError('bluetooth', 'BluetoothFailed', 'The glasses’ Bluetooth information could not be read. Move closer and connect again.');
    }
    this.stats.gattInfo = {
      firmware: typeof info.firmware === 'string' ? info.firmware : null,
      protocol: typeof info.protocol === 'number' ? info.protocol : null,
      framing: typeof info.framing === 'number' ? info.framing : null,
      mtu: typeof info.mtu === 'number' ? info.mtu : null,
    };
    if (info.framing !== FRAME_VERSION) {
      throw new ApiError(
        'bluetooth',
        'FramingMismatch',
        typeof info.framing === 'number'
          ? `The glasses use Bluetooth framing version ${info.framing}, this website version ${FRAME_VERSION}. Update the firmware or the website so they match.`
          : `The glasses run older VisionX firmware (Bluetooth framing version 1). Update the firmware to use Bluetooth with this website (version ${FRAME_VERSION}).`,
      );
    }
    if (typeof info.mtu === 'number') link.maxFrame = maxFrameForMtu(info.mtu);
  }

  async disconnect(): Promise<void> {
    this.stream?.stopReconnecting();
    this.detach();
    const device = this.device;
    this.device = null;
    if (device) {
      device.removeEventListener('gattserverdisconnected', this.onDisconnected);
      try {
        device.gatt?.disconnect();
      } catch {
        /* already down */
      }
    }
    this.code = null;
  }

  /** Removes listeners and fails every pending request. */
  private detach(): void {
    const link = this.link;
    this.link = null;
    this.authenticated = false;
    if (link) {
      link.response.removeEventListener('characteristicvaluechanged', link.onValue);
      if (link.server.connected) void link.response.stopNotifications().catch(() => undefined);
    }
    for (const [id, p] of this.pending) {
      clearTimeout(p.timer);
      p.reject(new ApiError('bluetooth', 'ConnectionLost', 'The Bluetooth connection was lost.'));
      this.pending.delete(id);
    }
    this.reassembler.reset();
  }

  private linkLost(): void {
    if (!this.link) return;
    this.stats.linkLosses++;
    this.detach();
    this.stream?.linkLost();
  }

  setCredentials(code: string | null): void {
    if (code !== this.code) this.authenticated = false;
    this.code = code;
  }

  async call<T>(method: HttpMethod, path: string, options: CallOptions = {}): Promise<T> {
    const op = operationFor(method, path, options);
    if (!op) throw requiresWifi(path);
    if (op.body.op !== 'info') await this.authenticate();
    return (await this.send(op.body, op.timeoutMs)) as T;
  }

  /** Sends the pairing code once per link (and after a code change). */
  private async authenticate(): Promise<void> {
    if (this.authenticated) return;
    if (!this.code) throw new ApiError('auth', 'Unauthorized', 'Enter the pairing code shown on the glasses.', 401);
    await this.send({ op: 'auth', token: this.code }, 10_000);
    this.authenticated = true;
  }

  /** One request at a time: its frames, then its response. */
  private send(body: Record<string, unknown>, timeoutMs: number): Promise<unknown> {
    const run = async () => {
      const link = this.link;
      if (!link) throw new ApiError('bluetooth', 'NotConnected', 'Bluetooth is not connected. Press Connect.');
      const id = this.nextId;
      this.nextId = this.nextId >= 0xffff ? 1 : this.nextId + 1;
      const message = encoder.encode(JSON.stringify({ v: PROTOCOL_VERSION, id, ...body }));
      const frames = buildFrames(message, link.maxFrame, this.counter);
      this.counter = (this.counter + 1) & 0xff;
      const answer = new Promise<unknown>((resolve, reject) => {
        const timer = setTimeout(() => {
          this.pending.delete(id);
          this.stats.timeouts++;
          reject(new ApiError('timeout', 'BluetoothTimeout', 'The glasses did not answer over Bluetooth in time.'));
        }, timeoutMs);
        this.pending.set(id, { resolve, reject, timer });
      });
      this.stats.requestsSent++;
      try {
        for (const frame of frames) {
          if (link.request.writeValueWithResponse) await link.request.writeValueWithResponse(frame);
          else await link.request.writeValue(frame);
          this.stats.framesSent++;
        }
      } catch (err) {
        const p = this.pending.get(id);
        if (p) {
          clearTimeout(p.timer);
          this.pending.delete(id);
        }
        throw describeBluetoothError(err, 'request');
      }
      return answer;
    };
    const result = this.chain.then(run, run);
    this.chain = result.catch(() => undefined);
    return result;
  }

  private onNotification(e: Event): void {
    const view = (e.target as BleCharacteristic | null)?.value;
    if (!view) return;
    const frame = new Uint8Array(view.buffer.slice(view.byteOffset, view.byteOffset + view.byteLength));
    this.stats.framesReceived++;
    const fed = this.reassembler.feed(frame);
    if (fed !== 'message' && fed !== 'partial') this.stats.framesRefused[fed] = (this.stats.framesRefused[fed] ?? 0) + 1;
    if (fed !== 'message' || !this.reassembler.message) return;
    this.stats.messagesReceived++;
    let msg: Record<string, unknown>;
    try {
      msg = JSON.parse(decoder.decode(this.reassembler.message)) as Record<string, unknown>;
    } catch {
      return;
    }
    if (typeof msg.event === 'string') {
      this.stream?.deliver(msg as DeviceEvent);
      return;
    }
    if (typeof msg.id !== 'number') return;
    // A framing error (id 0) fails the request in flight.
    const id = msg.id === 0 ? [...this.pending.keys()][0] : msg.id;
    const p = id === undefined ? undefined : this.pending.get(id);
    if (!p || id === undefined) return;
    clearTimeout(p.timer);
    this.pending.delete(id);
    if (msg.ok === true) {
      this.stats.responsesOk++;
      p.resolve(msg.result);
      return;
    }
    this.stats.responsesFailed++;
    const error = (msg.error ?? {}) as { code?: string; message?: string };
    if (error.code === 'FramingError') this.stats.framingErrorsFromDevice++;
    const status = typeof msg.status === 'number' ? msg.status : 500;
    if (status === 401) this.authenticated = false;
    p.reject(apiErrorFrom(status, error.code ?? 'Error', error.message ?? 'The glasses reported an error.', typeof msg.retryAfterS === 'number' ? msg.retryAfterS : null, 'device'));
  }

  openEvents(handlers: EventHandlers): EventStream {
    this.stream?.close();
    this.stream = new BleEventStream(this, handlers);
    return this.stream;
  }

  /** Reconnects to the same device (no chooser) and authenticates again. */
  async reattach(): Promise<'ok' | 'auth' | 'failed'> {
    if (!this.device) return 'failed';
    try {
      await this.attach();
      await this.authenticate();
      return 'ok';
    } catch (err) {
      if (err instanceof ApiError && err.kind === 'auth') return 'auth';
      this.detach();
      return 'failed';
    }
  }

  /** Readouts of this link for the Diagnostics section; never the pairing code. */
  diagnostics(): BleLinkDiagnostics {
    const s = this.stats;
    return {
      kind: 'ble',
      linked: this.linked,
      deviceName: this.device?.name ?? null,
      gattInfo: s.gattInfo ? { ...s.gattInfo } : null,
      sessionProtocol: s.sessionProtocol,
      sessionFraming: s.sessionFraming,
      maxFrame: this.link?.maxFrame ?? null,
      requestsSent: s.requestsSent,
      framesSent: s.framesSent,
      responsesOk: s.responsesOk,
      responsesFailed: s.responsesFailed,
      timeouts: s.timeouts,
      framingErrorsFromDevice: s.framingErrorsFromDevice,
      framesReceived: s.framesReceived,
      messagesReceived: s.messagesReceived,
      framesRefused: { ...s.framesRefused },
      linkLosses: s.linkLosses,
    };
  }

  get linked(): boolean {
    return this.link !== null && this.authenticated;
  }

  forgetStream(stream: BleEventStream): void {
    if (this.stream === stream) this.stream = null;
  }
}

/** Events over Bluetooth, with reconnection (1 s doubling to 30 s) after a lost link. */
class BleEventStream implements EventStream {
  private timer: ReturnType<typeof setTimeout> | null = null;
  private attempts = 0;
  private closed = false;

  constructor(
    private readonly transport: BLETransport,
    private readonly handlers: EventHandlers,
  ) {
    // The session was authenticated by the first command (pairing); the
    // device's DEVICE_CONNECTED event has already been sent at that point.
    handlers.onState(transport.linked ? 'live' : 'connecting', null);
  }

  deliver(event: DeviceEvent): void {
    if (this.closed) return;
    if (event.event === 'DEVICE_CONNECTED') this.handlers.onState('live', null);
    this.handlers.onEvent(event);
  }

  linkLost(): void {
    if (this.closed) return;
    this.schedule();
  }

  private schedule(): void {
    const delay = Math.min(30_000, 1000 * 2 ** this.attempts) * (0.8 + 0.4 * Math.random());
    this.attempts += 1;
    this.handlers.onState('retrying', Math.round(delay));
    this.timer = setTimeout(() => void this.retry(), delay);
  }

  private async retry(): Promise<void> {
    this.timer = null;
    if (this.closed) return;
    this.handlers.onState('connecting', null);
    const result = await this.transport.reattach();
    if (this.closed) return;
    if (result === 'ok') {
      this.attempts = 0;
      this.handlers.onState('live', null);
      this.handlers.onResync();
    } else if (result === 'auth') {
      this.handlers.onState('off', null);
      this.handlers.onAuthFailed();
    } else {
      this.schedule();
    }
  }

  reconnectNow(): void {
    if (this.closed || !this.timer) return;
    clearTimeout(this.timer);
    this.timer = null;
    this.attempts = 0;
    void this.retry();
  }

  stopReconnecting(): void {
    if (this.timer) clearTimeout(this.timer);
    this.timer = null;
  }

  close(): void {
    this.closed = true;
    this.stopReconnecting();
    this.transport.forgetStream(this);
    this.handlers.onState('off', null);
  }
}
