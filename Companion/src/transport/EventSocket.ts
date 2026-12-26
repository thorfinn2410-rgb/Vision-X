// The live event connection: the device's /ws, relayed by the gateway.
//
// - Authenticates immediately on open with the firmware's message
//   {"type":"auth","token":...}; the firmware closes unauthenticated sockets
//   after 5 s.
// - Heartbeat: sends the firmware's "ping" text every 15 s; the device
//   answers {"event":"PONG"}. A socket silent for 25 s is replaced.
// - Reconnects with exponential back-off (1 s doubling to 30 s, ±20 % jitter).
// - After a reconnect, onResync() tells the app to reload state: the device
//   drops events while no client is connected.

import type { DeviceEvent } from '../api/types';
import type { EventHandlers, EventStream } from './types';

export interface EventSocketOptions {
  url: string;
  token: () => string | null;
  handlers: EventHandlers;
  heartbeatMs?: number;
  silenceLimitMs?: number;
  authTimeoutMs?: number;
  maxBackoffMs?: number;
  /** For tests. */
  createSocket?: (url: string) => WebSocket;
  random?: () => number;
}

/** Close codes set by the gateway (server/device/wsProxy.js). */
export const GATEWAY_CLOSE = {
  notConnected: 4409,
  gatewayDisconnected: 4410,
  unreachable: 4502,
  deviceClosed: 4500,
} as const;

export function backoffDelay(attempt: number, maxMs: number, random: () => number): number {
  const base = Math.min(maxMs, 1000 * 2 ** attempt);
  return Math.round(base * (0.8 + 0.4 * random()));
}

export class EventSocket implements EventStream {
  private ws: WebSocket | null = null;
  private stopped = false;
  private attempts = 0;
  private wasLive = false;
  private live = false;
  private lastMessageAt = 0;
  private retryTimer: ReturnType<typeof setTimeout> | null = null;
  private authTimer: ReturnType<typeof setTimeout> | null = null;
  private heartbeat: ReturnType<typeof setInterval> | null = null;
  private readonly o: Required<Omit<EventSocketOptions, 'createSocket'>> & Pick<EventSocketOptions, 'createSocket'>;

  constructor(options: EventSocketOptions) {
    this.o = {
      heartbeatMs: 15_000,
      silenceLimitMs: 25_000,
      authTimeoutMs: 6_000,
      maxBackoffMs: 30_000,
      random: Math.random,
      ...options,
    };
    this.open();
  }

  close(): void {
    this.stopped = true;
    this.clearTimers();
    const ws = this.ws;
    this.ws = null;
    if (ws && ws.readyState <= WebSocket.OPEN) ws.close(1000);
    this.o.handlers.onState('off', null);
  }

  reconnectNow(): void {
    if (this.stopped || this.live) return;
    if (this.retryTimer) {
      clearTimeout(this.retryTimer);
      this.retryTimer = null;
    }
    this.attempts = 0;
    if (!this.ws) this.open();
  }

  private open(): void {
    if (this.stopped) return;
    const token = this.o.token();
    if (!token) {
      this.o.handlers.onAuthFailed();
      return;
    }
    this.o.handlers.onState('connecting', null);
    let ws: WebSocket;
    try {
      ws = this.o.createSocket ? this.o.createSocket(this.o.url) : new WebSocket(this.o.url);
    } catch {
      this.scheduleRetry();
      return;
    }
    this.ws = ws;
    ws.onopen = () => {
      if (this.ws !== ws) return;
      this.o.handlers.onState('authenticating', null);
      ws.send(JSON.stringify({ type: 'auth', token }));
      this.authTimer = setTimeout(() => {
        // No DEVICE_CONNECTED: treat as a broken connection and retry.
        if (!this.live) ws.close();
      }, this.o.authTimeoutMs);
    };
    ws.onmessage = (msg) => {
      if (this.ws !== ws || typeof msg.data !== 'string') return;
      this.lastMessageAt = Date.now();
      let event: DeviceEvent;
      try {
        event = JSON.parse(msg.data) as DeviceEvent;
      } catch {
        return;
      }
      if (typeof event?.event !== 'string') return;
      switch (event.event) {
        case 'AUTH_FAILED':
          this.stopped = true;
          this.clearTimers();
          this.o.handlers.onState('off', null);
          this.o.handlers.onAuthFailed();
          return;
        case 'DEVICE_CONNECTED':
          if (this.authTimer) clearTimeout(this.authTimer);
          this.authTimer = null;
          this.attempts = 0;
          this.live = true;
          this.startHeartbeat(ws);
          this.o.handlers.onState('live', null);
          if (this.wasLive) this.o.handlers.onResync();
          this.wasLive = true;
          this.o.handlers.onEvent(event);
          return;
        case 'PONG':
          return;
        default:
          this.o.handlers.onEvent(event);
      }
    };
    ws.onclose = (ev) => {
      if (this.ws !== ws) return;
      this.ws = null;
      this.live = false;
      this.clearTimers();
      if (this.stopped) return;
      if (ev.code === GATEWAY_CLOSE.gatewayDisconnected || ev.code === GATEWAY_CLOSE.notConnected) {
        this.stopped = true;
        this.o.handlers.onState('off', null);
        return;
      }
      this.scheduleRetry();
    };
    ws.onerror = () => {
      /* followed by onclose */
    };
  }

  private startHeartbeat(ws: WebSocket): void {
    this.lastMessageAt = Date.now();
    this.heartbeat = setInterval(() => {
      if (Date.now() - this.lastMessageAt > this.o.silenceLimitMs) {
        ws.close();
        return;
      }
      if (ws.readyState === WebSocket.OPEN) ws.send('ping');
    }, this.o.heartbeatMs);
  }

  private scheduleRetry(): void {
    const delay = backoffDelay(this.attempts, this.o.maxBackoffMs, this.o.random);
    this.attempts += 1;
    this.o.handlers.onState('retrying', delay);
    this.retryTimer = setTimeout(() => {
      this.retryTimer = null;
      this.open();
    }, delay);
  }

  private clearTimers(): void {
    if (this.retryTimer) clearTimeout(this.retryTimer);
    if (this.authTimer) clearTimeout(this.authTimer);
    if (this.heartbeat) clearInterval(this.heartbeat);
    this.retryTimer = this.authTimer = null;
    this.heartbeat = null;
  }
}
