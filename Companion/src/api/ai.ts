// The gateway's AI service (server/ai). API keys are sent to the local
// gateway only (Settings → AI provider) and never come back: the browser
// only learns whether a key is configured.

import { ApiError, describeNetworkFailure, errorFromResponse } from './errors';
import { companionAuth } from './companion';

/** Google Gemini is the only provider (gateway 1.1). */
export type ProviderId = 'gemini';

export interface AiModel {
  id: string;
  label: string;
  note: string;
}

export interface AiProviderStatus {
  id: ProviderId;
  label: string;
  company: string;
  keyPage: string;
  models: AiModel[];
  /** The selected model. */
  model: string;
  configured: boolean;
  /** Where the key is kept; null without a key. 'env' = GEMINI_API_KEY in .env. */
  keySource: 'keychain' | 'file' | 'memory' | 'env' | 'test' | null;
  keyError: string | null;
  /** The last key/model test for the selected model; null = not tested since the key or model changed. */
  test?: { ok: boolean; model: string; at: number; code: string | null; message: string | null } | null;
}

/** The global media default; a prompt's null override uses it. */
export interface AiMediaDefaults {
  photos: number;
  video: boolean;
  frames: number;
}

export interface AiTimeouts {
  analysisS: number;
  mediaWaitS: number;
}

export interface AiStatuses {
  internet: { state: 'unknown' | 'ok' | 'down'; at: number | null; httpStatus: number | null; error: string | null };
  provider: { state: 'unknown' | 'ok' | 'unavailable' | 'unreachable'; at: number | null; httpStatus: number | null; error: string | null };
  auth: { state: 'unknown' | 'noKey' | 'checking' | 'ok' | 'failed' | 'error'; at: number | null; model: string | null; code: string | null; message: string | null };
}

export interface AiStatus {
  provider: ProviderId;
  providerLabel: string;
  model: string;
  configured: boolean;
  /** One entry: Google Gemini. */
  providers: AiProviderStatus[];
  storage: { kind: 'keychain' | 'file' | 'memory'; location: string };
  media: AiMediaDefaults;
  timeouts: AiTimeouts;
  limits: {
    timeoutS: number;
    maxImages: number;
    maxPhotos: number;
    maxFrames: number;
    analysisTimeoutS: [number, number];
    mediaWaitS: [number, number];
  };
  statuses: AiStatuses;
  catalogChecked: string;
  /** e.g. "The saved model … is no longer offered; using …". */
  notices: string[];
}

const JSON_POST = { 'Content-Type': 'application/json', 'X-VisionX-Request': '1' };

async function call<T>(url: string, init: RequestInit, timeoutMs: number, signal?: AbortSignal): Promise<T> {
  let res: Response;
  const deadline = AbortSignal.timeout(timeoutMs);
  try {
    // Every /ai route needs this computer or the pairing code (localOrPaired).
    const headers = { ...companionAuth(), ...(init.headers as Record<string, string> | undefined) };
    res = await fetch(url, { cache: 'no-store', ...init, headers, signal: signal ? AbortSignal.any([signal, deadline]) : deadline });
  } catch (err) {
    if (signal?.aborted) throw err;
    if (deadline.aborted) throw new ApiError('timeout', 'AiTimeout', 'The website’s server did not answer in time.');
    throw await describeNetworkFailure(err, 'The local server', 'gateway');
  }
  if (!res.ok) throw await errorFromResponse(res, 'ai');
  return (await res.json()) as T;
}

export function getAiStatus(): Promise<AiStatus> {
  return call('/ai/status', {}, 8000);
}

export function saveAiSettings(change: { model?: string; media?: Partial<AiMediaDefaults>; timeouts?: Partial<AiTimeouts> }): Promise<AiStatus> {
  return call('/ai/settings', { method: 'POST', headers: JSON_POST, body: JSON.stringify(change) }, 8000);
}

/** The key goes to the local gateway, which stores it (Keychain or a 0600 file); it is never kept in the browser. */
export function saveAiKey(provider: ProviderId, apiKey: string): Promise<AiStatus> {
  return call(`/ai/keys/${provider}`, { method: 'POST', headers: JSON_POST, body: JSON.stringify({ apiKey }) }, 15000);
}

export function clearAiKey(provider: ProviderId): Promise<AiStatus> {
  return call(`/ai/keys/${provider}`, { method: 'DELETE', headers: { 'X-VisionX-Request': '1' } }, 15000);
}

/** A free model lookup at the provider: checks the key and that the model is available to it. */
export function testAiProvider(model: string, signal?: AbortSignal): Promise<{ ok: true; provider: ProviderId; model: string }> {
  return call('/ai/test', { method: 'POST', headers: JSON_POST, body: JSON.stringify({ model }) }, 30000, signal);
}
