// SIMULATED Web Bluetooth device for unit tests: speaks the VXB2 framing and
// answers like the firmware's BleSession (lib/BleLink). It exercises the
// website's BLETransport plumbing only; it is not the glasses and proves
// nothing about the real GATT service, pairing or radio.

import { buildFrames, maxFrameForMtu, Reassembler } from '../transport/ble/framing';
import { BLE_UUIDS, type BleApi, type BleCharacteristic, type BleDevice, type BleGattServer, type BleService } from '../transport/BLETransport';
import { CODE, makeStatus } from './fakeTransport';

const enc = new TextEncoder();
const dec = new TextDecoder();

class FakeCharacteristic extends EventTarget implements BleCharacteristic {
  value: DataView | null = null;
  notifying = false;
  constructor(private readonly onWrite: (bytes: Uint8Array) => void, private readonly read: () => Uint8Array) {
    super();
  }
  async readValue(): Promise<DataView> {
    const bytes = this.read();
    return new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  }
  async writeValueWithResponse(value: BufferSource): Promise<void> {
    this.onWrite(new Uint8Array(value instanceof ArrayBuffer ? value : (value as ArrayBufferView).buffer.slice(0)));
  }
  async writeValue(value: BufferSource): Promise<void> {
    return this.writeValueWithResponse(value);
  }
  async startNotifications(): Promise<BleCharacteristic> {
    this.notifying = true;
    return this;
  }
  async stopNotifications(): Promise<BleCharacteristic> {
    this.notifying = false;
    return this;
  }
  notify(bytes: Uint8Array): void {
    if (!this.notifying) return;
    this.value = new DataView(bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength));
    this.dispatchEvent(new Event('characteristicvaluechanged'));
  }
}

export class SimulatedVisionX {
  token = CODE;
  mtu = 23;
  /** Info "framing" (null: absent, as in firmware before framing version 2). */
  framing: number | null = 2;
  /** Fields replacing those of the session's info response (firmware: "protocol" and "framing" as on Info). */
  sessionInfo: Record<string, unknown> = {};
  authenticated = false;
  requests: Array<Record<string, unknown>> = [];
  failPairing = false;
  hasService = true;
  /** Recorded firmware responses by op (test/fixtures/contract/device/ble_*.json); the request's id replaces theirs. */
  replies: Record<string, Record<string, unknown>> = {};
  /** An event (recorded fixture) sent right after a successful recorded `auth` reply. */
  afterAuth: Record<string, unknown> | null = null;
  connected = false;
  displayTexts: string[] = [];
  /** Next response: only its first frame is sent (an incomplete transfer; the rest is lost). */
  truncateNextResponse = false;
  /** Next request: answered with the firmware's FramingError (id 0), as after lost frames. */
  framingErrorNext = false;
  private counter = 0;
  private reassembler = new Reassembler(1024);
  readonly response: FakeCharacteristic;
  readonly request: FakeCharacteristic;
  readonly info: FakeCharacteristic;
  readonly device: BleDevice & EventTarget;

  constructor() {
    this.response = new FakeCharacteristic(() => undefined, () => new Uint8Array());
    this.request = new FakeCharacteristic((frame) => this.onFrame(frame), () => new Uint8Array());
    this.info = new FakeCharacteristic(
      () => undefined,
      () => enc.encode(JSON.stringify({ service: 'VisionX', name: 'VisionX V1', firmware: '1.3.0-dev', protocol: 1, ...(this.framing === null ? {} : { framing: this.framing }), mtu: this.mtu })),
    );
    const response = this.response;
    const sim = this;
    const service: BleService = {
      async getCharacteristic(uuid: string) {
        if (uuid === BLE_UUIDS.info) return sim.info;
        if (uuid === BLE_UUIDS.request) return sim.request;
        if (uuid === BLE_UUIDS.response) return response;
        throw new DOMException('No characteristic', 'NotFoundError');
      },
    };
    const gatt: BleGattServer = {
      get connected() {
        return sim.connected;
      },
      async connect() {
        sim.connected = true;
        return gatt;
      },
      disconnect() {
        if (!sim.connected) return;
        sim.connected = false;
        sim.authenticated = false;
        sim.device.dispatchEvent(new Event('gattserverdisconnected'));
      },
      async getPrimaryService(uuid: string) {
        if (uuid !== BLE_UUIDS.service || !sim.hasService) throw new DOMException('No service', 'NotFoundError');
        return service;
      },
    };
    const target = new EventTarget() as BleDevice & EventTarget;
    Object.assign(target, { id: 'sim-1', name: 'VisionX', gatt });
    this.device = target;
    const start = response.startNotifications.bind(response);
    response.startNotifications = async () => {
      if (sim.failPairing) throw new DOMException('Authentication failed.', 'SecurityError');
      return start();
    };
  }

  /** The radio link drops (out of range, glasses restarted). */
  dropLink(): void {
    this.device.gatt?.disconnect();
  }

  /** An event, as the firmware's worker sends it. */
  emit(event: Record<string, unknown>): void {
    this.send({ timeMs: 1, source: 'device', ...event });
  }

  /** A continuation frame whose START never came (the page must refuse it). */
  sendOrphanFrame(): void {
    this.response.notify(new Uint8Array([0x22, (this.counter++) & 0xff, 0x00, 0x01, 0x7d]));
  }

  private send(obj: unknown): void {
    let frames = buildFrames(enc.encode(JSON.stringify(obj)), maxFrameForMtu(this.mtu), this.counter++);
    if (this.truncateNextResponse && typeof (obj as { id?: unknown }).id === 'number' && frames.length > 1) {
      this.truncateNextResponse = false;
      frames = frames.slice(0, 1);
    }
    for (const frame of frames) this.response.notify(frame);
  }

  private onFrame(frame: Uint8Array): void {
    if (frame.length > maxFrameForMtu(this.mtu)) throw new DOMException('Value too long', 'InvalidModificationError');
    if (this.reassembler.feed(frame) !== 'message' || !this.reassembler.message) return;
    const req = JSON.parse(dec.decode(this.reassembler.message)) as Record<string, unknown>;
    this.requests.push(req);
    if (this.framingErrorNext) {
      this.framingErrorNext = false;
      const error = { code: 'FramingError', message: 'Frames were lost; the request was dropped' };
      queueMicrotask(() => this.send({ id: 0, ok: false, status: 400, error }));
      return;
    }
    queueMicrotask(() => this.answer(req));
  }

  private answer(req: Record<string, unknown>): void {
    const id = req.id;
    const recorded = this.replies[String(req.op)];
    if (recorded) {
      this.send({ ...recorded, id });
      if (req.op === 'auth' && recorded.ok === true && this.afterAuth) this.send(this.afterAuth);
      return;
    }
    const ok = (result: unknown) => this.send({ id, ok: true, result });
    const fail = (status: number, code: string, message: string, extra: Record<string, unknown> = {}) =>
      this.send({ id, ok: false, status, error: { code, message }, ...extra });
    switch (req.op) {
      case 'info':
        return ok({
          name: 'VisionX V1',
          apiVersion: 1,
          firmware: '1.3.0-dev',
          authRequired: true,
          pairingCodeExists: true,
          transport: 'ble',
          protocol: 1,
          ...(this.framing === null ? {} : { framing: this.framing }),
          ...this.sessionInfo,
        });
      case 'auth':
        if (req.token !== this.token) return fail(401, 'Unauthorized', 'Pair this dashboard');
        this.authenticated = true;
        ok({ authenticated: true });
        return this.emit({ event: 'DEVICE_CONNECTED', apiVersion: 1, firmware: '1.3.0-dev' });
    }
    if (!this.authenticated) return fail(401, 'Unauthorized', 'Pair this dashboard');
    switch (req.op) {
      case 'status':
        return ok(makeStatus());
      case 'capture':
        ok({ photo: { id: 4, name: 'IMG_000004.jpg', sizeBytes: 48211 } });
        return this.emit({ event: 'CAPTURE_COMPLETE', photo: { id: 4, name: 'IMG_000004.jpg', sizeBytes: 48211 } });
      case 'display':
        this.displayTexts.push(String(req.text));
        return ok({ ok: true, cleared: req.text === '', pages: 1, truncatedOnDisplay: false });
      case 'videoStart':
        return ok({ recording: true, durationMs: req.durationMs ?? 10000 });
      case 'videoStop':
        return ok({ ok: true });
      case 'photos':
        return ok({ total: 0, before: null, limit: req.limit, more: false, photos: [] });
      default:
        return fail(400, 'UnknownOperation', 'Unknown op');
    }
  }
}

export function fakeNavigator(sim: SimulatedVisionX | null, opts: { cancel?: boolean } = {}): Navigator {
  const bluetooth: BleApi = {
    async getAvailability() {
      return true;
    },
    async requestDevice(options) {
      if (opts.cancel || !sim) throw new DOMException('User cancelled the requestDevice() chooser.', 'NotFoundError');
      if (!options.filters.some((f) => f.services.includes(BLE_UUIDS.service))) throw new Error('filter missing the VisionX service');
      return sim.device;
    },
  };
  return { bluetooth } as unknown as Navigator;
}
