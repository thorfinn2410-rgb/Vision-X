// MOCK ONLY. A fake of the gateway's V1 release endpoints for UI tests
// (fetch is stubbed): /gateway/health, /gateway/overview,
// /gateway/pair/request, /library/*, /ai/prompts*, /ai/selection,
// /ai/statuses/refresh and /ai/jobs*. It follows docs/V1_RELEASE_API.md; no gateway,
// device or AI provider is involved, and nothing here proves the real ones work.

import type { AiStatuses } from '../api/ai';
import type { Job, JobState, LibraryItem, LibraryTransfer, Overview, Prompt } from '../api/companion';

type Reply = { status: number; body: unknown; bytes?: Uint8Array; headers?: Record<string, string> };

export const NOW = 1_780_000_000_000;

export function makeItem(patch: Partial<LibraryItem> & { name: string }): LibraryItem {
  const video = patch.name.startsWith('VID_');
  return {
    key: `visionx~${video ? 'video' : 'photo'}~${patch.name}~1000`,
    kind: video ? 'video' : 'photo',
    device: 'visionx',
    deviceId: Number(/(\d+)/.exec(patch.name)?.[1] ?? 1),
    sizeBytes: 1000,
    status: 'synced',
    firstSeenAt: NOW,
    syncedAt: NOW,
    sha256: 'ab'.repeat(32),
    attempts: 1,
    error: null,
    video: video ? { durationMs: 5000, frames: 40, width: 640, height: 480 } : null,
    ...patch,
  };
}

function seedPrompts(): Prompt[] {
  const p = (id: string, name: string, text: string, extra: Partial<Prompt> = {}): Prompt => ({
    id,
    name,
    text,
    photos: 3,
    video: true,
    frames: 8,
    builtIn: true,
    createdAt: NOW,
    updatedAt: NOW,
    ...extra,
  });
  return [
    p('general', 'General Scene Description', 'Describe the scene.'),
    p('product', 'Product Analysis', 'Identify the product.'),
    p('video', 'Video Scene Summary', 'Summarize the video.', { photos: 0 }),
  ];
}

export class FakeCompanion {
  health: { ok: true; version: string; startedAt: number; uptimeMs: number } | null = { ok: true, version: '1.4.0', startedAt: NOW, uptimeMs: 60_000 };
  items: LibraryItem[] = [];
  prompts: Prompt[] = seedPrompts();
  activeId = 'general';
  defaultId = 'general';
  jobs: Job[] = [];
  requests: Array<{ method: string; url: string; body: any; auth: string | null }> = [];
  /** How a new job ends when it is first read: the final state and its details. */
  outcome: Partial<Job> = { state: 'done', answer: 'A desk with a laptop and a mug.' };
  /** The global media default (GET /ai/status `media`) for prompts whose overrides are null. */
  media = { photos: 3, video: true, frames: 8 };
  /** Library page size for the fake cursor. */
  pageSize = 60;
  overviewPatch: (o: Overview) => Overview = (o) => o;
  /** The AI layers as the gateway last checked them. */
  statuses: AiStatuses = {
    internet: { state: 'ok', at: NOW - 5_000, httpStatus: 200, error: null },
    provider: { state: 'ok', at: NOW - 5_000, httpStatus: 200, error: null },
    auth: { state: 'ok', at: NOW - 60_000, model: 'gemini-3.8-flash', code: null, message: null },
  };
  /** Gateway AI notices (overview `ai.notices`); DELETE /ai/notices clears them. */
  notices: string[] = [];
  /** The file the sync is copying now. */
  transfer: LibraryTransfer | null = null;
  /** The one-use manual selection (/ai/selection). */
  selection: { keys: string[]; setAt: number | null; max: number } = { keys: [], setAt: null, max: 16 };
  deletedBuiltIns: string[] = [];
  /** POST /gateway/pair/request: 202 by default; set to another status to test the refusals. */
  pairReply: Reply = { status: 202, body: { shown: true, shownForMs: 60_000, device: { host: 'visionx.local', address: '192.168.1.23' }, info: null } };

  overview(): Overview {
    const last = this.jobs[0] ?? null;
    return this.overviewPatch({
      serverTime: NOW,
      gateway: { ok: true, version: '1.4.0', access: 'local', https: false },
      device: { selected: true, host: 'visionx.local', address: '192.168.1.23', firmware: '1.5.0', reachable: true, lastCheckedAt: NOW, error: null, apiVersion: 2, protocol: 'v2', deviceId: 'vx-0a1b2c3d', cardId: 'card-77', wrongDevice: null },
      deviceAuth: { state: 'live', paired: true, remembered: true, background: true, lastLiveAt: NOW, lastError: null, reconnects: 0 },
      library: {
        photos: this.items.filter((i) => i.kind === 'photo').length,
        videos: this.items.filter((i) => i.kind === 'video').length,
        pending: this.count('pending'),
        failed: this.count('failed'),
        damaged: this.items.filter((i) => i.integrity === 'damaged').length,
        syncing: false,
        lastSyncAt: NOW,
        lastError: null,
        freeBytes: 50e9,
        lowSpace: false,
        queue: { pending: this.count('pending'), downloading: this.count('downloading'), verifying: this.count('verifying'), failed: this.count('failed'), total: this.items.length },
        transfer: this.transfer,
      },
      ai: {
        provider: 'gemini',
        providerLabel: 'Google Gemini',
        model: 'gemini-3.8-flash',
        configured: true,
        test: { ok: true, model: 'gemini-3.8-flash', at: NOW, code: null, message: null },
        lastJob: last,
        keyError: null,
        notices: [...this.notices],
        statuses: { ...this.statuses, job: null },
      },
      jobs: { running: null, waiting: 0 },
    });
  }

  private count(status: LibraryItem['status']) {
    return this.items.filter((i) => i.status === status).length;
  }

  private list() {
    const restorable = seedPrompts()
      .filter((p) => this.deletedBuiltIns.includes(p.id))
      .map((p) => ({ id: p.id, name: p.name }));
    return { prompts: this.prompts, activeId: this.activeId, defaultId: this.defaultId, deletedBuiltIns: [...this.deletedBuiltIns], restorable };
  }

  private newJob(body: any, trigger: Job['trigger'] = 'website'): Job {
    const prompt = this.prompts.find((p) => p.id === (body.promptId ?? this.activeId)) ?? this.prompts[0];
    // Without explicit keys a job takes the one-use manual selection, like server/ai/jobs.js.
    const manual = !body.mediaKeys && trigger !== 'rerun' && this.selection.keys.length ? [...this.selection.keys] : null;
    if (manual) this.selection = { ...this.selection, keys: [], setAt: null };
    const keys: string[] | null = body.mediaKeys ?? manual;
    const media = keys
      ? keys.map((key: string) => {
          const item = this.items.find((i) => i.key === key);
          return { key, kind: item?.kind ?? 'photo', name: item?.name ?? key, sizeBytes: item?.sizeBytes ?? 0 };
        })
      : [];
    const job: Job = {
      id: `job-${this.jobs.length + 1}`,
      version: 2,
      trigger,
      rerunOf: null,
      requestId: null,
      dedupeKey: null,
      state: 'queued',
      errorStage: null,
      errorCode: null,
      errorMessage: null,
      provider: 'gemini',
      providerLabel: 'Google Gemini',
      model: body.model ?? 'gemini-3.8-flash',
      modelUsed: null,
      promptId: prompt.id,
      promptName: prompt.name,
      promptText: body.promptText ?? prompt.text,
      mediaRule: this.rule(prompt),
      selectionSource: trigger === 'rerun' ? 'rerun' : body.mediaKeys ? 'request' : manual ? 'manual' : 'profile',
      requestedKeys: keys,
      media,
      skipped: [],
      createdAt: NOW + this.jobs.length,
      startedAt: null,
      mediaReadyAt: null,
      aiStartedAt: null,
      aiFinishedAt: null,
      finishedAt: null,
      durationMs: null,
      aiMs: null,
      history: [{ state: 'queued', at: NOW }],
      answer: null,
      summary: null,
      summarySource: null,
      cutOff: false,
      finishReason: null,
      attempts: 0,
      requestBytes: null,
      notes: [],
      delivery: { requested: !!body.deliverToGlasses, state: body.deliverToGlasses ? 'pending' : 'none', answerId: null, totalPages: 0, summaryPages: 0, windowPages: null, attempts: 0, deliveredAt: null, error: null },
    };
    this.jobs.unshift(job);
    return job;
  }

  /** Test helper: a job that already ran (trigger 'glasses' = an encoder long press), ending as `outcome`. */
  addJob(body: any, trigger: Job['trigger'] = 'website'): Job {
    return this.settle(this.newJob(body, trigger));
  }

  private rule(p: Prompt) {
    return { photos: p.photos ?? this.media.photos, video: p.video ?? this.media.video, frames: p.frames ?? this.media.frames };
  }

  /** The job as it is read: the first read applies `outcome`, with the states it passed through. */
  private settle(job: Job): Job {
    if (job.state !== 'queued') return job;
    const final = (this.outcome.state ?? 'done') as JobState;
    const flow: JobState[] = ['queued', 'waitingMedia', 'running'];
    if (job.delivery.requested) flow.push('delivering');
    const reached = final === 'failed' ? flow.slice(0, ({ preflight: 1, media: 2, ai: 3, delivery: 4 } as Record<string, number>)[this.outcome.errorStage ?? 'ai'] ?? 3) : flow;
    Object.assign(job, { modelUsed: job.model, startedAt: NOW, finishedAt: final === 'running' ? null : NOW + 4200 }, this.outcome, {
      history: [...reached, ...(final === 'running' ? [] : [final])].map((state, i) => ({ state, at: NOW + i * 500 })),
    });
    if (job.delivery.requested) {
      if (final === 'done') Object.assign(job.delivery, { state: 'delivered', deliveredAt: NOW, answerId: 1, totalPages: 3, attempts: 1 });
      else if (final === 'deliveryFailed') Object.assign(job.delivery, { state: 'failed', attempts: 1, error: job.errorMessage });
    }
    return job;
  }

  private summary(job: Job) {
    const { answer, promptText, ...rest } = job;
    void promptText;
    return { ...rest, answerPreview: answer?.slice(0, 160) };
  }

  async handle(url: string, method: string, body: any, auth: string | null): Promise<Reply | null> {
    const u = new URL(url, 'http://localhost');
    const path = u.pathname;
    const known =
      path.startsWith('/gateway/health') ||
      path.startsWith('/gateway/overview') ||
      path === '/gateway/pair/request' ||
      path.startsWith('/library/') ||
      path.startsWith('/ai/prompts') ||
      path.startsWith('/ai/jobs') ||
      path === '/ai/selection' ||
      path === '/ai/statuses/refresh';
    if (!known) return null;
    this.requests.push({ method, url, body, auth });
    if (path === '/gateway/health') return this.health ? { status: 200, body: this.health } : null;
    if (path === '/gateway/overview') return { status: 200, body: this.overview() };
    if (path === '/gateway/pair/request') return this.pairReply;
    if (path === '/ai/statuses/refresh') {
      this.statuses = {
        internet: { ...this.statuses.internet, at: NOW + 1_000 },
        provider: { ...this.statuses.provider, at: NOW + 1_000 },
        auth: { ...this.statuses.auth, at: NOW + 1_000 },
      };
      return { status: 200, body: this.statuses };
    }
    if (path === '/ai/selection') {
      if (method === 'PUT') {
        const keys: string[] = body?.keys ?? [];
        if (keys.length > this.selection.max) return { status: 400, body: { error: { code: 'AiBadRequest', message: `At most ${this.selection.max} items.` } } };
        this.selection = { ...this.selection, keys: [...keys], setAt: keys.length ? NOW : null };
      } else if (method === 'DELETE') this.selection = { ...this.selection, keys: [], setAt: null };
      return { status: 200, body: { ...this.selection, keys: [...this.selection.keys] } };
    }

    if (path === '/library/status') {
      const o = this.overview().library;
      return { status: 200, body: { root: '/state/Media', ...o, removed: this.items.filter((i) => i.status === 'removed').length, active: null, waiting: 0, minFreeBytes: 2e9 } };
    }
    if (path === '/library/sync' && method === 'POST') return this.handle('/library/status', 'GET', null, auth);
    if (path === '/library/items') {
      const kind = u.searchParams.get('kind');
      const status = u.searchParams.get('status');
      const q = u.searchParams.get('q')?.toLowerCase();
      const integrity = u.searchParams.get('integrity');
      const before = u.searchParams.get('before');
      let list = this.items.filter(
        (i) => (!kind || i.kind === kind) && (!status || i.status === status) && (!q || i.name.toLowerCase().includes(q)) && (!integrity || (i.integrity ?? 'ok') === integrity),
      );
      if (u.searchParams.get('order') === 'oldest') list = [...list].reverse();
      if (before) list = list.slice(list.findIndex((i) => i.key === before) + 1);
      const page = list.slice(0, this.pageSize);
      return { status: 200, body: { items: page, nextCursor: list.length > page.length ? page[page.length - 1].key : null } };
    }
    const item = /^\/library\/items\/([^/]+)(\/\w+)?$/.exec(path);
    if (item) {
      const key = decodeURIComponent(item[1]);
      const it = this.items.find((i) => i.key === key);
      if (!it) return { status: 404, body: { error: { code: 'NotFound', message: 'No such item.' } } };
      const sub = item[2];
      if (!sub && method === 'DELETE') {
        Object.assign(it, { status: 'removed', syncedAt: null });
        return { status: 200, body: it };
      }
      if (sub === '/retry') {
        Object.assign(it, { status: 'pending', error: null });
        return { status: 200, body: it };
      }
      if (sub === '/file' || sub === '/thumb') return { status: 200, body: null, bytes: new Uint8Array([0xff, 0xd8, 0xff, 0xd9]) };
      if (sub === '/frames') {
        const count = Number(u.searchParams.get('count') ?? 8);
        return { status: 200, body: { frames: Array.from({ length: count }, (_, i) => ({ index: i * 3, timeMs: i * 400, dataUrl: 'data:image/jpeg;base64,/9j/' })) } };
      }
      return { status: 200, body: it };
    }

    if (path === '/ai/prompts' && method === 'GET') return { status: 200, body: this.list() };
    if (path === '/ai/prompts' && method === 'POST') {
      const p: Prompt = { id: `p${this.prompts.length + 1}`, photos: null, video: null, frames: null, ...body, builtIn: false, createdAt: NOW, updatedAt: NOW };
      this.prompts.push(p);
      return { status: 200, body: p };
    }
    if (path === '/ai/prompts/active' || path === '/ai/prompts/default') {
      if (path.endsWith('active')) this.activeId = body.id;
      else this.defaultId = body.id;
      return { status: 200, body: this.list() };
    }
    const prompt = /^\/ai\/prompts\/([^/]+)(\/\w+)?$/.exec(path);
    if (prompt && prompt[2] === '/reset' && this.deletedBuiltIns.includes(decodeURIComponent(prompt[1]))) {
      const seed = seedPrompts().find((x) => x.id === decodeURIComponent(prompt[1]))!;
      this.deletedBuiltIns = this.deletedBuiltIns.filter((id) => id !== seed.id);
      this.prompts.push(seed);
      return { status: 200, body: seed };
    }
    if (prompt) {
      const p = this.prompts.find((x) => x.id === decodeURIComponent(prompt[1]));
      if (!p) return { status: 404, body: { error: { code: 'NotFound', message: 'No such prompt.' } } };
      const sub = prompt[2];
      if (!sub && method === 'PUT') {
        Object.assign(p, body, { updatedAt: p.updatedAt + 1 });
        return { status: 200, body: p };
      }
      if (!sub && method === 'DELETE') {
        if (p.id === this.defaultId || this.prompts.length === 1) return { status: 409, body: { error: { code: 'PromptProtected', message: 'The default prompt cannot be deleted.' } } };
        this.prompts = this.prompts.filter((x) => x !== p);
        if (p.builtIn) this.deletedBuiltIns.push(p.id); // a tombstone, like server/ai/prompts.js
        if (this.activeId === p.id) this.activeId = this.defaultId;
        return { status: 200, body: this.list() };
      }
      if (sub === '/duplicate') {
        const copy = { ...p, id: `p${this.prompts.length + 1}`, name: `${p.name} (copy)`, builtIn: false };
        this.prompts.push(copy);
        return { status: 200, body: copy };
      }
      if (sub === '/reset') return { status: 200, body: p };
      if (sub === '/preview') {
        const rule = this.rule(p);
        const photos = this.items.filter((i) => i.kind === 'photo' && i.status === 'synced').slice(0, rule.photos);
        const video = rule.video ? this.items.find((i) => i.kind === 'video' && i.status === 'synced') : undefined;
        const media = [...photos.map((i) => ({ key: i.key, kind: i.kind, name: i.name })), ...(video ? [{ key: video.key, kind: video.kind, name: video.name, frames: rule.frames }] : [])];
        const selectionSource = this.selection.keys.length ? 'manual' : p.photos === null && p.video === null && p.frames === null ? 'default' : 'profile';
        return { status: 200, body: { system: 'You are VisionX.', user: p.text, mediaRule: rule, selectionSource, media, problems: media.length ? [] : ['The library has no synced media yet.'] } };
      }
      return { status: 200, body: p };
    }

    if (path === '/ai/jobs' && method === 'GET') {
      const limit = Number(u.searchParams.get('limit') ?? 30);
      const before = u.searchParams.get('before');
      const promptId = u.searchParams.get('promptId');
      const states = u.searchParams.get('state')?.split(',');
      const triggers = u.searchParams.get('trigger')?.split(',');
      const from = u.searchParams.has('from') ? Number(u.searchParams.get('from')) : null;
      const to = u.searchParams.has('to') ? Number(u.searchParams.get('to')) : null;
      let list = this.jobs.filter(
        (j) =>
          (!promptId || j.promptId === promptId) &&
          (!states || states.includes(j.state)) &&
          (!triggers || triggers.includes(j.trigger)) &&
          (from === null || j.createdAt >= from) &&
          (to === null || j.createdAt <= to),
      );
      if (before) list = list.slice(list.findIndex((j) => j.id === before) + 1);
      const page = list.slice(0, limit);
      return { status: 200, body: { jobs: page.map((j) => this.summary(j)), nextCursor: list.length > page.length ? page[page.length - 1].id : null } };
    }
    if (path === '/ai/jobs' && method === 'POST') return { status: 202, body: this.newJob(body) };
    const job = /^\/ai\/jobs\/([^/]+)(\/\w+)?$/.exec(path);
    if (job) {
      const j = this.jobs.find((x) => x.id === decodeURIComponent(job[1]));
      if (!j) return { status: 404, body: { error: { code: 'NotFound', message: 'No such job.' } } };
      const sub = job[2];
      if (sub === '/cancel') {
        Object.assign(j, { state: 'cancelled', finishedAt: NOW + 1000 });
        j.history.push({ state: 'cancelled', at: NOW + 1000 });
        return { status: 200, body: j };
      }
      if (sub === '/resend') {
        if (j.state !== 'deliveryFailed' && j.state !== 'done') return { status: 409, body: { error: { code: 'AiBadRequest', message: 'Only a finished answer can be sent again.' } } };
        Object.assign(j, { state: 'done', errorStage: null, errorCode: null, errorMessage: null });
        Object.assign(j.delivery, { requested: true, state: 'delivered', deliveredAt: NOW + 2000, answerId: 2, totalPages: 3, attempts: j.delivery.attempts + 1, error: null });
        j.history.push({ state: 'delivering', at: NOW + 2000 }, { state: 'done', at: NOW + 2100 });
        return { status: 200, body: j };
      }
      if (sub === '/rerun') {
        const copy = this.newJob({ ...body, promptId: j.promptId, promptText: j.promptText, model: body.model ?? j.model }, 'rerun');
        copy.rerunOf = j.id;
        copy.media = j.media;
        return { status: 202, body: copy };
      }
      return { status: 200, body: this.settle(j) };
    }
    return { status: 404, body: { error: { code: 'NotFound', message: 'No such endpoint.' } } };
  }
}
