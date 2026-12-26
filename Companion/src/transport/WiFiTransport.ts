// Wi-Fi: the firmware's HTTP API and WebSocket, reached through the local
// gateway on the website's own origin (/gateway, /device). The browser never
// calls the ESP32 directly, so the ESP32 needs no CORS entry for this site.

import { ApiError, describeNetworkFailure, errorFromResponse } from '../api/errors';
import type { DeviceInfo } from '../api/types';
import { EventSocket } from './EventSocket';
import type {
  Availability,
  CallOptions,
  ConnectResult,
  DeviceTransport,
  EventHandlers,
  EventStream,
  HttpMethod,
} from './types';

const DEFAULT_TIMEOUT_MS = 10_000;

/** Every request carries it; the gateway refuses state-changing requests without it (CSRF). */
export const REQUEST_HEADER = { 'X-VisionX-Request': '1' } as const;

interface GatewayState {
  device: { host: string; address: string } | null;
  info: DeviceInfo | null;
  defaultDevice: string;
}

export class WiFiTransport implements DeviceTransport {
  readonly kind = 'wifi' as const;
  readonly label = 'Wi-Fi';
  private code: string | null = null;
  /** The last code this tab used: phones on the LAN need it to choose or drop the glasses (localOrPaired). */
  private gatewayCode: string | null = null;
  defaultAddress = 'visionx.local';

  async availability(): Promise<Availability> {
    return { available: true, reason: null };
  }

  async current(): Promise<ConnectResult | null> {
    const state = await this.gateway<GatewayState>('GET', '/gateway/state');
    this.defaultAddress = state.defaultDevice || 'visionx.local';
    return state.device && state.info ? { address: state.device.host, info: state.info } : null;
  }

  async connect(address: string): Promise<ConnectResult> {
    const result = await this.gateway<{ device: { host: string }; info: DeviceInfo }>(
      'POST',
      '/gateway/connect',
      { host: address },
      12_000,
      this.gatewayAuth(),
    );
    return { address: result.device.host, info: result.info };
  }

  async disconnect(): Promise<void> {
    const auth = this.gatewayAuth();
    this.code = null;
    this.gatewayCode = null;
    await this.gateway('POST', '/gateway/disconnect', undefined, 8_000, auth);
  }

  setCredentials(code: string | null): void {
    this.code = code;
    if (code) this.gatewayCode = code;
  }

  private gatewayAuth(): Record<string, string> {
    const code = this.code ?? this.gatewayCode;
    return code ? { Authorization: `Bearer ${code}` } : {};
  }

  /** This tab's pairing code as a header (phones need it for /library and /ai/jobs). */
  authHeader(): Record<string, string> {
    return this.code ? { Authorization: `Bearer ${this.code}` } : {};
  }

  /**
   * The pairing the gateway remembers (this computer only; POST so the CSRF
   * header is required). Null when nothing is remembered or the gateway
   * refuses (e.g. a phone).
   */
  async rememberedPairing(): Promise<{ device: string; code: string } | null> {
    try {
      const r = await this.gateway<{ remembered: boolean; device?: string; code?: string }>('POST', '/gateway/pairing/restore', {}, 15_000);
      return r.remembered && typeof r.device === 'string' && typeof r.code === 'string' ? { device: r.device, code: r.code } : null;
    } catch {
      return null;
    }
  }

  async call<T>(method: HttpMethod, path: string, options: CallOptions = {}): Promise<T> {
    const headers: Record<string, string> = { ...REQUEST_HEADER };
    if (this.code) headers.Authorization = `Bearer ${this.code}`;
    let body: BodyInit | undefined;
    if (options.binary) {
      headers['Content-Type'] = 'application/octet-stream';
      body = options.binary as Uint8Array<ArrayBuffer>;
    } else if (options.json !== undefined) {
      headers['Content-Type'] = 'application/json';
      body = JSON.stringify(options.json);
    }
    const timeout = AbortSignal.timeout((options.timeoutMs ?? DEFAULT_TIMEOUT_MS) + 2_000);
    const signal = options.signal ? AbortSignal.any([options.signal, timeout]) : timeout;
    let res: Response;
    try {
      res = await fetch(`/device${path}${queryString(options.query)}`, { method, headers, body, signal, cache: 'no-store' });
    } catch (err) {
      if (options.signal?.aborted) throw err;
      throw await describeNetworkFailure(err, 'The glasses', 'device');
    }
    if (!res.ok) throw await errorFromResponse(res, 'device');
    return (await res.json()) as T;
  }

  openEvents(handlers: EventHandlers): EventStream {
    const scheme = location.protocol === 'https:' ? 'wss' : 'ws';
    return new EventSocket({ url: `${scheme}://${location.host}/device/ws`, token: () => this.code, handlers });
  }

  /** A gateway request with this tab's pairing code (background operation). */
  gatewayAuthorized<T>(method: HttpMethod, path: string, json?: unknown): Promise<T> {
    if (!this.code) return Promise.reject(new ApiError('auth', 'Unauthorized', 'Pair with the glasses first.', 401));
    return this.gateway<T>(method, path, json, 12_000, { Authorization: `Bearer ${this.code}` });
  }

  private async gateway<T>(method: HttpMethod, path: string, json?: unknown, timeoutMs = 8_000, extra: Record<string, string> = {}): Promise<T> {
    let res: Response;
    try {
      res = await fetch(path, {
        method,
        headers: { ...REQUEST_HEADER, ...extra, ...(json === undefined ? {} : { 'Content-Type': 'application/json' }) },
        body: json === undefined ? undefined : JSON.stringify(json),
        signal: AbortSignal.timeout(timeoutMs),
        cache: 'no-store',
      });
    } catch (err) {
      throw await describeNetworkFailure(err, 'The local server', 'gateway');
    }
    if (!res.ok) throw await errorFromResponse(res, 'gateway');
    return (await res.json()) as T;
  }
}

export function queryString(query?: Record<string, number | undefined>): string {
  if (!query) return '';
  const params = new URLSearchParams();
  for (const [key, value] of Object.entries(query)) {
    if (value !== undefined) params.set(key, String(value));
  }
  const text = params.toString();
  return text ? `?${text}` : '';
}
