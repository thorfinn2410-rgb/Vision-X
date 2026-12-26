// The gateway's V1 release endpoints (docs/V1_RELEASE_API.md): health and the
// layered overview, the remembered pairing, the Mac media library, Prompt
// Studio and the AI jobs (history). The microSD card stays the original; the
// library is the Mac's second copy.

import { ApiError, describeNetworkFailure, errorFromResponse } from './errors';
import type { AiMediaDefaults, AiStatuses, AiTimeouts, ProviderId } from './ai';

const CSRF = { 'X-VisionX-Request': '1' } as const;

/**
 * The pairing code of this tab, when it has one: phones in LAN mode need it
 * for /library and /ai/jobs. On this computer (loopback) it is not needed.
 */
let authProvider: () => Record<string, string> = () => ({});
export function setCompanionAuth(provider: () => Record<string, string>): void {
  authProvider = provider;
}
/** The pairing-code header for requests from another device on the LAN (empty on this computer before pairing). */
export function companionAuth(): Record<string, string> {
  return authProvider();
}

async function call<T>(url: string, init: RequestInit = {}, timeoutMs = 10_000, what = 'The local server'): Promise<T> {
  const method = init.method ?? 'GET';
  const headers: Record<string, string> = { ...authProvider(), ...(init.headers as Record<string, string> | undefined) };
  if (method !== 'GET') Object.assign(headers, CSRF);
  if (init.body !== undefined && typeof init.body === 'string') headers['Content-Type'] = 'application/json';
  const deadline = AbortSignal.timeout(timeoutMs);
  const signal = init.signal ? AbortSignal.any([init.signal, deadline]) : deadline;
  let res: Response;
  try {
    res = await fetch(url, { cache: 'no-store', ...init, headers, signal });
  } catch (err) {
    if (init.signal?.aborted) throw new ApiError('timeout', 'Cancelled', 'Cancelled.');
    if (deadline.aborted) throw new ApiError('timeout', 'ClientTimeout', `${what} did not answer in time.`);
    throw await describeNetworkFailure(err, what, 'gateway');
  }
  if (!res.ok) throw await errorFromResponse(res, url.startsWith('/ai/') ? 'ai' : 'gateway');
  return (await res.json()) as T;
}

const post = <T>(url: string, body: unknown = {}, timeoutMs?: number) => call<T>(url, { method: 'POST', body: JSON.stringify(body) }, timeoutMs);
const put = <T>(url: string, body: unknown) => call<T>(url, { method: 'PUT', body: JSON.stringify(body) });
const del = <T>(url: string) => call<T>(url, { method: 'DELETE' });

// ---- gateway ------------------------------------------------------------------

export interface GatewayHealth {
  ok: boolean;
  version: string;
  startedAt: number;
  uptimeMs: number;
}

export interface AiTest {
  ok: boolean;
  model: string;
  at: number;
  code: string | null;
  message: string | null;
}

/** server/device/session.js pickStatus: a summary of GET /api/status, not the full status. */
export interface GatewayDeviceStatus {
  at: number;
  ageMs: number;
  live: boolean;
  apiVersion: number | null;
  state: string | null;
  firmware: string | null;
  fault: string | null;
  uptimeMs: number | null;
  recording: { active?: boolean; elapsedMs?: number; durationMs?: number } | null;
  storage: { state?: string; freeBytes?: number | null; totalBytes?: number | null; imageCount?: number | null; videoCount?: number | null } | null;
}

export interface Overview {
  serverTime: number;
  gateway: { ok: boolean; version: string; access: 'local' | 'lan'; https: boolean };
  device: {
    selected: boolean;
    host: string | null;
    address: string | null;
    firmware: string | null;
    reachable: boolean | null;
    lastCheckedAt: number | null;
    error: string | null;
    /** Protocol v2 (firmware 1.5.0): the glasses' identity; v1 firmware runs in reduced mode with `warning`. */
    apiVersion?: number | null;
    protocol?: 'v2' | 'v1' | null;
    warning?: string | null;
    deviceId?: string | null;
    cardId?: string | null;
    /** Other glasses answer at the paired address: the pairing code is not sent to them. */
    wrongDevice?: { expected: string; found: string | null; at: number } | null;
    recording?: boolean;
    /** The gateway's summary of the glasses' GET /api/status, last polled (null for unpaired phones). */
    status?: GatewayDeviceStatus | null;
  };
  deviceAuth: {
    state: string;
    paired: boolean;
    remembered: boolean;
    background: boolean;
    lastLiveAt: number | null;
    lastError: string | null;
    reconnects: number;
  };
  library: {
    photos: number;
    videos: number;
    pending: number;
    failed: number;
    /** Synced exact copies of files the card itself holds damaged. */
    damaged?: number;
    syncing: boolean;
    lastSyncAt: number | null;
    lastError: string | null;
    freeBytes: number | null;
    lowSpace: boolean;
    lastSuccessAt?: number | null;
    mode?: 'v2' | 'v1' | null;
    warning?: string | null;
    paused?: LibraryPause;
    queue?: LibraryQueueCounts;
    transfer?: LibraryTransfer | null;
  };
  ai: {
    provider: ProviderId;
    providerLabel: string;
    model: string;
    configured: boolean;
    test: AiTest | null;
    lastJob: JobSummary | null;
    keyError?: string | null;
    notices?: string[];
    /** Separate layers: the internet, Gemini answering, the key, the current job. */
    statuses?: AiStatuses & { job: JobSummary | null };
    media?: AiMediaDefaults;
    timeouts?: AiTimeouts;
  };
  jobs: { running: JobSummary | null; waiting: number };
}

/** GET /gateway/health: no auth, no device access. Resolves null when the local server does not answer. */
export async function getHealth(timeoutMs = 3000): Promise<GatewayHealth | null> {
  try {
    const res = await fetch('/gateway/health', { cache: 'no-store', signal: AbortSignal.timeout(timeoutMs) });
    if (!res.ok) return null;
    return (await res.json()) as GatewayHealth;
  } catch {
    return null;
  }
}

export const getOverview = () => call<Overview>('/gateway/overview', {}, 8000);

export interface RememberedPairing {
  remembered: boolean;
  device?: string;
  code?: string;
  reachable?: boolean;
}

/** This computer only: the pairing the gateway remembers, so the user is not asked again. */
export const restorePairing = () => post<RememberedPairing>('/gateway/pairing/restore', {}, 15_000);

// ---- media library -------------------------------------------------------------

export type LibraryStatusName = 'pending' | 'downloading' | 'verifying' | 'synced' | 'failed' | 'removed';

/** Why downloads are not running (null: they run). */
export type LibraryPause = 'lowSpace' | 'wrongDevice' | 'notConnected' | 'recording' | null;
export interface LibraryQueueCounts {
  pending: number;
  downloading: number;
  verifying: number;
  failed: number;
  total: number;
}
export interface LibraryTransfer {
  key: string;
  name: string;
  kind: 'photo' | 'video';
  state: LibraryStatusName;
  bytes: number;
  totalBytes: number;
  resumedFrom: number;
  startedAt: number;
}

export interface LibraryItem {
  key: string;
  kind: 'photo' | 'video';
  device: string;
  deviceId: number;
  name: string;
  sizeBytes: number;
  status: LibraryStatusName;
  firstSeenAt: number;
  syncedAt: number | null;
  sha256: string | null;
  attempts: number;
  error: string | null;
  video: { durationMs: number; frames: number; width: number; height: number } | null;
  /** Protocol v2: the glasses' deviceId and the card's id; null for 1.x entries. */
  glassesId?: string | null;
  cardId?: string | null;
  crc32?: string | null;
  capturedAt?: number | null;
  /** Whether the glasses' clock was set when the file was captured. */
  timeValid?: boolean | null;
  nextRetryAt?: number | null;
  partBytes?: number;
  /** After the copy: 'damaged' = an exact copy (CRC-32 matched) of a file the card itself holds damaged. */
  integrity?: 'ok' | 'damaged' | null;
  damagedReason?: string | null;
  damagedDetail?: string | null;
}

export interface LibraryStatus {
  root: string;
  photos: number;
  videos: number;
  pending: number;
  failed: number;
  removed: number;
  /** Synced exact copies of files the card itself holds damaged. */
  damaged?: number;
  syncing: boolean;
  active: LibraryItem | null;
  waiting: number;
  lastSyncAt: number | null;
  lastError: string | null;
  freeBytes: number | null;
  minFreeBytes: number;
  lowSpace: boolean;
  lastSuccessAt?: number | null;
  mode?: 'v2' | 'v1' | null;
  warning?: string | null;
  paused?: LibraryPause;
  queue?: LibraryQueueCounts;
  queueItems?: Array<{ key: string; kind: 'photo' | 'video'; name: string; state: LibraryStatusName; attempts: number; nextRetryAt: number | null; partBytes: number; sizeBytes: number; error: string | null }>;
  transfer?: LibraryTransfer | null;
}

export interface LibraryQuery {
  kind?: 'photo' | 'video';
  status?: LibraryStatusName;
  integrity?: 'ok' | 'damaged';
  q?: string;
  order?: 'newest' | 'oldest';
  before?: string | null;
  limit?: number;
}

const k = (key: string) => encodeURIComponent(key);

export function libraryItemsUrl(query: LibraryQuery): string {
  const params = new URLSearchParams();
  if (query.kind) params.set('kind', query.kind);
  if (query.status) params.set('status', query.status);
  if (query.integrity) params.set('integrity', query.integrity);
  if (query.q?.trim()) params.set('q', query.q.trim());
  if (query.order === 'oldest') params.set('order', 'oldest');
  if (query.before) params.set('before', query.before);
  params.set('limit', String(query.limit ?? 60));
  return `/library/items?${params.toString()}`;
}

export const getLibraryStatus = () => call<LibraryStatus>('/library/status');
export const listLibrary = (query: LibraryQuery) => call<{ items: LibraryItem[]; nextCursor: string | null }>(libraryItemsUrl(query));
export const getLibraryItem = (key: string) => call<LibraryItem>(`/library/items/${k(key)}`);
export const deleteLocalCopy = (key: string) => del<LibraryItem>(`/library/items/${k(key)}`);
export const retryItem = (key: string) => post<LibraryItem>(`/library/items/${k(key)}/retry`);
export const syncLibrary = () => post<LibraryStatus>('/library/sync', {}, 30_000);
export const libraryFileUrl = (key: string, download = false) => `/library/items/${k(key)}/file${download ? '?download=1' : ''}`;
/** A small JPEG for grids: a video's poster or a scaled-down photo (never the full photo). */
export const libraryThumbUrl = (key: string) => `/library/items/${k(key)}/thumb`;

export interface VideoFrame {
  index: number;
  timeMs: number;
  dataUrl: string;
}
export const getVideoFrames = (key: string, count = 8) => call<{ frames: VideoFrame[] }>(`/library/items/${k(key)}/frames?count=${count}`, {}, 30_000);

/** The file (or with `thumb`, its thumbnail) as a Blob, with this tab's pairing code when it has one (phones). */
export async function fetchLibraryFile(key: string, signal?: AbortSignal, thumb = false): Promise<Blob> {
  let res: Response;
  try {
    res = await fetch(thumb ? libraryThumbUrl(key) : libraryFileUrl(key), { headers: authProvider(), signal, cache: thumb ? 'default' : 'no-store' });
  } catch (err) {
    if (signal?.aborted) throw new ApiError('timeout', 'Cancelled', 'Cancelled.');
    throw await describeNetworkFailure(err, 'The library file', 'gateway');
  }
  if (!res.ok) throw await errorFromResponse(res, 'gateway');
  return res.blob();
}

// ---- prompts -----------------------------------------------------------------------

export interface Prompt {
  id: string;
  name: string;
  text: string;
  /** Media overrides; null = the global default (GET /ai/status `media`). */
  photos: number | null;
  video: boolean | null;
  frames: number | null;
  builtIn: boolean;
  createdAt: number;
  updatedAt: number;
}

export interface PromptList {
  prompts: Prompt[];
  activeId: string;
  defaultId: string;
  /** Built-in prompts the user deleted; POST /ai/prompts/:id/reset restores one. */
  deletedBuiltIns?: string[];
  /** The same, by name. */
  restorable?: Array<{ id: string; name: string }>;
}

export type PromptDraft = Pick<Prompt, 'name' | 'text' | 'photos' | 'video' | 'frames'>;

export type SelectionSource = 'request' | 'manual' | 'profile' | 'default' | 'rerun';

export interface MediaRule {
  photos: number;
  video: boolean;
  frames: number;
}

export interface PromptPreview {
  system: string;
  user: string;
  mediaRule: MediaRule;
  selectionSource: SelectionSource;
  media: Array<{ key: string; kind: 'photo' | 'video'; name: string; frames?: number }>;
  problems: string[];
}

export const PROMPT_LIMITS = { name: 80, text: 4000, photosMax: 6, framesMin: 1, framesMax: 12 } as const;

export const listPrompts = () => call<PromptList>('/ai/prompts');
export const createPrompt = (draft: PromptDraft) => post<Prompt>('/ai/prompts', draft);
export const updatePrompt = (id: string, draft: Partial<PromptDraft>) => put<Prompt>(`/ai/prompts/${k(id)}`, draft);
export const deletePrompt = (id: string) => del<PromptList>(`/ai/prompts/${k(id)}`);
export const duplicatePrompt = (id: string) => post<Prompt>(`/ai/prompts/${k(id)}/duplicate`);
export const resetPrompt = (id: string) => post<Prompt>(`/ai/prompts/${k(id)}/reset`);
export const setActivePrompt = (id: string) => post<PromptList>('/ai/prompts/active', { id });
export const setDefaultPrompt = (id: string) => post<PromptList>('/ai/prompts/default', { id });
export const previewPrompt = (id: string) => call<PromptPreview>(`/ai/prompts/${k(id)}/preview`);

// ---- the one-use manual media selection ---------------------------------------------

/** Library items the next AI job uses instead of the prompt's media; cleared by that job. */
export interface Selection {
  keys: string[];
  setAt: number | null;
  max: number;
}
export const getSelection = () => call<Selection>('/ai/selection');
export const setSelection = (keys: string[]) => put<Selection>('/ai/selection', { keys });
export const clearSelection = () => del<Selection>('/ai/selection');

// ---- AI notices and checks ------------------------------------------------------------

/** Dismisses the AI notices (e.g. "the saved model is no longer offered"). */
export const dismissAiNotices = () => del<{ notices: string[] }>('/ai/notices');
/** Checks the internet and the key at Google now (a free model lookup); returns the statuses. */
export const refreshAiStatuses = () => post<AiStatuses>('/ai/statuses/refresh', {}, 30_000);

// ---- jobs ------------------------------------------------------------------------------

export const JOB_FLOW = ['queued', 'waitingMedia', 'running', 'delivering', 'done'] as const;
export type JobFlowState = (typeof JOB_FLOW)[number];
export type JobState = JobFlowState | 'failed' | 'deliveryFailed' | 'cancelled';
export type ErrorStage = 'preflight' | 'media' | 'ai' | 'delivery';

export interface JobMedia {
  key: string | null;
  kind: 'photo' | 'video' | 'upload';
  name: string;
  sizeBytes: number;
  frames?: Array<{ index: number; timeMs: number }>;
  totalFrames?: number;
}

export interface JobDelivery {
  requested: boolean;
  state: 'none' | 'pending' | 'delivered' | 'failed';
  answerId: number | null;
  totalPages: number;
  summaryPages: number;
  windowPages: number | null;
  attempts: number;
  deliveredAt: number | null;
  error: string | null;
}

export interface JobSummary {
  id: string;
  version?: number;
  /** 'upload' only in old history. */
  trigger: 'glasses' | 'website' | 'rerun' | 'upload';
  rerunOf: string | null;
  requestId: number | null;
  dedupeKey?: string | null;
  state: JobState;
  errorStage: ErrorStage | null;
  errorCode: string | null;
  errorMessage: string | null;
  provider: ProviderId;
  providerLabel: string;
  model: string;
  modelUsed: string | null;
  promptId: string | null;
  promptName: string;
  mediaRule: MediaRule;
  selectionSource: SelectionSource;
  requestedKeys: string[] | null;
  media: JobMedia[];
  skipped: Array<{ key: string; name: string; reason: string }>;
  createdAt: number;
  startedAt: number | null;
  mediaReadyAt: number | null;
  aiStartedAt: number | null;
  aiFinishedAt: number | null;
  finishedAt: number | null;
  durationMs: number | null;
  aiMs: number | null;
  history: Array<{ state: JobState; at: number }>;
  /** Shown first (null for unpaired LAN phones in the overview). */
  summary: string | null;
  summarySource: 'model' | 'derived' | null;
  cutOff: boolean;
  finishReason: string | null;
  attempts: number;
  requestBytes: number | null;
  notes: string[];
  delivery: JobDelivery;
  answerPreview?: string | null;
}

export interface Job extends JobSummary {
  answer: string | null;
  promptText: string;
}

export function jobFinished(state: JobState): boolean {
  return state === 'done' || state === 'failed' || state === 'deliveryFailed' || state === 'cancelled';
}

export interface NewJob {
  mediaKeys?: string[];
  promptId?: string;
  promptText?: string;
  model?: string;
  deliverToGlasses?: boolean;
}

export interface JobQuery {
  before?: string | null;
  limit?: number;
  promptId?: string;
  states?: JobState[];
  triggers?: Array<JobSummary['trigger']>;
  /** createdAt bounds (ms, inclusive). */
  from?: number | null;
  to?: number | null;
}

export function jobsUrl(q: JobQuery = {}): string {
  const params = new URLSearchParams({ limit: String(q.limit ?? 30) });
  if (q.before) params.set('before', q.before);
  if (q.promptId) params.set('promptId', q.promptId);
  if (q.states?.length) params.set('state', q.states.join(','));
  if (q.triggers?.length) params.set('trigger', q.triggers.join(','));
  if (q.from !== null && q.from !== undefined) params.set('from', String(q.from));
  if (q.to !== null && q.to !== undefined) params.set('to', String(q.to));
  return `/ai/jobs?${params.toString()}`;
}

export const listJobs = (q: JobQuery = {}) => call<{ jobs: JobSummary[]; nextCursor: string | null }>(jobsUrl(q));
export const getJob = (id: string) => call<Job>(`/ai/jobs/${k(id)}`);
export const createJob = (job: NewJob) => post<Job>('/ai/jobs', job, 15_000);
export const cancelJob = (id: string) => post<Job>(`/ai/jobs/${k(id)}/cancel`);
export const rerunJob = (id: string, change: { model?: string; deliverToGlasses?: boolean } = {}) => post<Job>(`/ai/jobs/${k(id)}/rerun`, change, 15_000);
/** Sends a finished job's answer to the glasses again (deliveryFailed or done). */
export const resendJob = (id: string) => post<Job>(`/ai/jobs/${k(id)}/resend`, {}, 30_000);
