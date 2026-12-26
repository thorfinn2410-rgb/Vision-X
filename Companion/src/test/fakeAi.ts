// A fake of the gateway's /ai/* endpoints for UI tests (fetch is stubbed).
// It answers like server/ai/routes.js; Google Gemini is the only provider and
// is never contacted.

import { vi } from 'vitest';
import type { AiMediaDefaults, AiStatus, AiTimeouts, ProviderId } from '../api/ai';
import type { FakeCompanion } from './fakeCompanion';

type Reply = { status: number; body: unknown; bytes?: Uint8Array; headers?: Record<string, string> };

const MODELS: AiStatus['providers'][number]['models'] = [
  { id: 'gemini-3.8-flash', label: 'Gemini 3.8 Flash', note: 'stable, newest Flash' },
  { id: 'gemini-3.5-flash-lite', label: 'Gemini 3.5 Flash-Lite', note: 'stable, lowest cost' },
];

export class FakeAiGateway {
  model = 'gemini-3.8-flash';
  /** Whether a Gemini key is saved. */
  configured: boolean;
  media: AiMediaDefaults = { photos: 3, video: true, frames: 8 };
  timeouts: AiTimeouts = { analysisS: 90, mediaWaitS: 60 };
  /** MOCK: the V1 release endpoints (library, prompts, jobs, overview), when a test adds them. */
  companion: FakeCompanion | null = null;
  /** MOCK: providers[0].test and notices as the gateway reports them. */
  lastTest: { ok: boolean; model: string; at: number; code: string | null; message: string | null } | null = null;
  notices: string[] = [];
  requests: Array<{ method: string; url: string; body: any }> = [];
  /** Overrides /ai/test. */
  test: (body: any) => Reply | Promise<Reply> = (body) => ({ status: 200, body: { ok: true, provider: 'gemini', model: body.model ?? this.model } });

  constructor(configured: ProviderId[] = []) {
    this.configured = configured.includes('gemini');
  }

  status(): AiStatus {
    return {
      provider: 'gemini',
      providerLabel: 'Google Gemini',
      model: this.model,
      configured: this.configured,
      providers: [
        {
          id: 'gemini',
          label: 'Google Gemini',
          company: 'Google',
          keyPage: 'https://example.invalid/keys',
          models: MODELS,
          model: this.model,
          configured: this.configured,
          keySource: this.configured ? 'keychain' : null,
          keyError: null,
          test: this.lastTest,
        },
      ],
      storage: { kind: 'keychain', location: 'macOS Keychain (login keychain), service “VisionX Companion AI”' },
      media: { ...this.media },
      timeouts: { ...this.timeouts },
      limits: { timeoutS: 90, maxImages: 18, maxPhotos: 6, maxFrames: 12, analysisTimeoutS: [30, 180], mediaWaitS: [10, 300] },
      statuses: {
        internet: { state: 'ok', at: 1, httpStatus: 200, error: null },
        provider: { state: 'unknown', at: null, httpStatus: null, error: null },
        auth: { state: this.configured ? 'unknown' : 'noKey', at: null, model: null, code: null, message: null },
      },
      catalogChecked: '2026-11-03',
      notices: this.notices,
    };
  }

  async handle(url: string, init: RequestInit = {}): Promise<Reply | null> {
    const method = init.method ?? 'GET';
    const body = typeof init.body === 'string' ? JSON.parse(init.body) : null;
    if (this.companion) {
      const auth = (init.headers as Record<string, string> | undefined)?.Authorization ?? null;
      const reply = await this.companion.handle(url, method, body, auth);
      if (reply) return reply;
    }
    if (!url.startsWith('/ai/')) return null;
    this.requests.push({ method, url, body });
    if (url === '/ai/status') return { status: 200, body: this.status() };
    if (url === '/ai/settings') {
      if (body.provider !== undefined && body.provider !== 'gemini') return { status: 400, body: { error: { code: 'AiBadRequest', message: 'Only Google Gemini is supported.' } } };
      if (body.model) this.model = body.model;
      if (body.media) this.media = { ...this.media, ...body.media };
      if (body.timeouts) this.timeouts = { ...this.timeouts, ...body.timeouts };
      return { status: 200, body: this.status() };
    }
    const key = /^\/ai\/keys\/(\w+)$/.exec(url);
    if (key) {
      if (key[1] !== 'gemini') return { status: 400, body: { error: { code: 'AiBadRequest', message: 'Only Google Gemini is supported.' } } };
      this.configured = method !== 'DELETE';
      return { status: 200, body: this.status() };
    }
    if (url === '/ai/test') return this.test(body);
    if (url === '/ai/notices' && method === 'DELETE') {
      this.notices = [];
      if (this.companion) this.companion.notices = [];
      return { status: 200, body: { notices: [] } };
    }
    return { status: 404, body: { error: { code: 'NotFound', message: 'No such endpoint.' } } };
  }

  /** Stubs fetch: /ai/* here, everything else 404. */
  install() {
    const fetchMock = vi.fn(async (url: string, init?: RequestInit) => {
      const signal = init?.signal;
      const reply = this.handle(url, init);
      const r = signal
        ? await Promise.race([
            reply,
            new Promise<never>((_, reject) => {
              if (signal.aborted) reject(new DOMException('Aborted', 'AbortError'));
              signal.addEventListener('abort', () => reject(new DOMException('Aborted', 'AbortError')));
            }),
          ])
        : await reply;
      if (!r) return new Response('{}', { status: 404 });
      if (r.bytes) return new Response(r.bytes as Uint8Array<ArrayBuffer>, { status: r.status, headers: { 'Content-Type': 'image/jpeg' } });
      return new Response(JSON.stringify(r.body), { status: r.status, headers: { 'Content-Type': 'application/json', ...r.headers } });
    });
    vi.stubGlobal('fetch', fetchMock);
    return fetchMock;
  }
}
