// The local gateway's own endpoints: first pairing, background operation
// and phone access.

import { companionAuth, type JobSummary } from './companion';
import { describeNetworkFailure, errorFromResponse } from './errors';

export type SessionState = 'idle' | 'connecting' | 'authenticating' | 'live' | 'retrying' | 'authFailed';

export interface BackgroundSettings {
  autoAnswer: boolean;
  displayMs: number;
  /** The active Prompt Studio prompt (what the encoder uses); prompts are edited in Prompt Studio only. */
  activePromptId: string;
  activePromptName: string;
}

/** POST /gateway/background/settings: the prompt is no longer set here (400). */
export type BackgroundSettingsChange = Partial<Pick<BackgroundSettings, 'autoAnswer' | 'displayMs'>>;

/** GET /gateway/background (server/app.js backgroundState()). Times are the server's clock (ms since 1970). */
export interface BackgroundState {
  /** The server's clock when it answered; ages are computed against it. */
  serverTime: number;
  background: { enabled: boolean; device: string | null };
  gateway: { access: 'local' | 'lan'; https: boolean; uptimeMs: number };
  events: {
    state: SessionState;
    since: number;
    paired: boolean;
    browsers: number;
    lastLiveAt: number | null;
    lastEventAt: number | null;
    reconnects: number;
    lastError: string | null;
    recentEvents: Array<{ at: number; event: string }>;
  };
  /** AI jobs (server/ai/jobs.js): the glasses' requests and the website's. */
  processor: {
    enabled: boolean;
    aiConfigured: boolean;
    running: JobSummary | null;
    waiting: number;
    lastJob: JobSummary | null;
  };
  settings: BackgroundSettings;
  /** Google Gemini and its model (Settings → AI provider), which also answers the glasses. */
  ai: { configured: boolean; provider: string; model: string };
}

/** GET /gateway/access (server/access.js). */
export interface AccessInfo {
  mode: 'local' | 'lan';
  local: { http: string; https: string | null };
  addresses: string[];
  mdnsName: string;
  urls: { http: string[]; https: string[] };
  preferredUrl: string | null;
  qrSvg: string | null;
  https: boolean;
  caCertificateUrl: string | null;
}

export async function getAccessInfo(): Promise<AccessInfo> {
  let res: Response;
  try {
    res = await fetch('/gateway/access', { cache: 'no-store', signal: AbortSignal.timeout(5000) });
  } catch (err) {
    throw await describeNetworkFailure(err, 'The local server', 'gateway');
  }
  if (!res.ok) throw await errorFromResponse(res, 'gateway');
  return (await res.json()) as AccessInfo;
}

/**
 * POST /gateway/pair/request: the glasses show their pairing code on the
 * OLED (the code itself never travels over the network). 202 shown; 409 the
 * glasses are recording; 429 shown moments ago (Retry-After); 503 no code
 * yet; 501 firmware too old; 401 another device may not choose glasses.
 */
export type PairRequestResult =
  | { ok: true; shownForMs: number; device: { host: string; address: string } | null }
  | { ok: false; status: number; code: string; message: string; retryAfterS: number | null };

export async function requestPairCode(host?: string): Promise<PairRequestResult> {
  let res: Response;
  try {
    res = await fetch('/gateway/pair/request', {
      method: 'POST',
      cache: 'no-store',
      headers: { 'Content-Type': 'application/json', 'X-VisionX-Request': '1', ...companionAuth() },
      body: JSON.stringify(host ? { host } : {}),
      signal: AbortSignal.timeout(15_000),
    });
  } catch (err) {
    throw await describeNetworkFailure(err, 'The local server', 'gateway');
  }
  let body: { shownForMs?: unknown; device?: { host: string; address: string }; error?: { code?: unknown; message?: unknown; retryAfterS?: unknown } } | null = null;
  try {
    body = await res.json();
  } catch {
    /* not JSON */
  }
  if (res.status === 202) return { ok: true, shownForMs: Number(body?.shownForMs) || 60_000, device: body?.device ?? null };
  const header = Number.parseInt(res.headers.get('retry-after') ?? '', 10);
  const fromBody = Number(body?.error?.retryAfterS);
  return {
    ok: false,
    status: res.status,
    code: typeof body?.error?.code === 'string' ? body.error.code : `HTTP${res.status}`,
    message: typeof body?.error?.message === 'string' ? body.error.message : `The local server answered HTTP ${res.status}.`,
    retryAfterS: Number.isFinite(header) ? header : Number.isFinite(fromBody) ? fromBody : null,
  };
}
