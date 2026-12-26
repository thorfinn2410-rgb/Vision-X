// The transport abstraction: how the website reaches a VisionX.
//
// WiFiTransport: HTTP and WebSocket through the local gateway to the
// firmware's API. BLETransport: Web Bluetooth to the firmware's GATT service
// (firmware 1.3.0-dev, framing VXB2); it carries a subset of the API.

import type { DeviceEvent, DeviceInfo } from '../api/types';

export type TransportKind = 'wifi' | 'ble';

export interface Availability {
  available: boolean;
  /** Why the transport cannot be used here, in words for the user. */
  reason: string | null;
  /** Bluetooth only: whether this browser itself offers Web Bluetooth. */
  browserSupport?: boolean;
}

export type HttpMethod = 'GET' | 'POST';

export interface CallOptions {
  query?: Record<string, number | undefined>;
  json?: unknown;
  binary?: Uint8Array;
  /** Until the response arrives. Defaults to 10 s. */
  timeoutMs?: number;
  signal?: AbortSignal;
}

/** State of the live event connection. */
export type LiveState = 'off' | 'connecting' | 'authenticating' | 'live' | 'retrying';

export interface EventHandlers {
  onEvent(event: DeviceEvent): void;
  onState(state: LiveState, retryInMs: number | null): void;
  /** The device refused the pairing code on the event connection. */
  onAuthFailed(): void;
  /** The event connection came back after a drop: events may have been missed. */
  onResync(): void;
}

export interface EventStream {
  close(): void;
  /** Skip the back-off wait and try now (e.g. when the page becomes visible). */
  reconnectNow(): void;
}

export interface ConnectResult {
  /** The address as the user knows it, e.g. "visionx.local" or "192.168.1.23". */
  address: string;
  info: DeviceInfo;
}

/**
 * What the Bluetooth link itself reports, measured in this browser: the Info
 * characteristic, the session versions and counts of this tab's frames and
 * requests. The firmware's own transfer counters (dropped frames, aborted
 * notifications) go to its serial log only; the API does not report them.
 */
export interface BleLinkDiagnostics {
  kind: 'ble';
  linked: boolean;
  deviceName: string | null;
  /** The Info characteristic, as last read (null before the first read). */
  gattInfo: { firmware: string | null; protocol: number | null; framing: number | null; mtu: number | null } | null;
  /** "protocol" / "framing" of the session info response (null: not sent). */
  sessionProtocol: number | null;
  sessionFraming: number | null;
  /** Frame size in use, header included: min(MTU - 3, 512). */
  maxFrame: number | null;
  requestsSent: number;
  framesSent: number;
  responsesOk: number;
  responsesFailed: number;
  timeouts: number;
  /** FramingError responses from the glasses (they refused frames from this page). */
  framingErrorsFromDevice: number;
  framesReceived: number;
  messagesReceived: number;
  /** Received frames refused by this page's reassembler, by result. */
  framesRefused: Record<string, number>;
  linkLosses: number;
}

export type TransportDiagnostics = BleLinkDiagnostics;

export interface DeviceTransport {
  readonly kind: TransportKind;
  readonly label: string;
  availability(): Promise<Availability>;
  /** A device this transport is already attached to (e.g. after a page reload), or null. */
  current(): Promise<ConnectResult | null>;
  /** Locates the device and reads its public information. Does not pair. */
  connect(address: string): Promise<ConnectResult>;
  disconnect(): Promise<void>;
  /** The pairing code sent with every request; null clears it. */
  setCredentials(code: string | null): void;
  call<T>(method: HttpMethod, path: string, options?: CallOptions): Promise<T>;
  openEvents(handlers: EventHandlers): EventStream;
  /** Link-level readouts, where the transport has any (Bluetooth). */
  diagnostics?(): TransportDiagnostics | null;
}
