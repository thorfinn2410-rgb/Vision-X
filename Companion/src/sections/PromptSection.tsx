import { useCallback, useEffect, useMemo, useState } from 'react';
import {
  createJob,
  createPrompt,
  deletePrompt,
  duplicatePrompt,
  listJobs,
  listPrompts,
  previewPrompt,
  PROMPT_LIMITS,
  resetPrompt,
  setActivePrompt,
  setDefaultPrompt,
  updatePrompt,
  type Job,
  type JobSummary,
  type Prompt,
  type PromptDraft,
  type PromptList,
  type PromptPreview,
} from '../api/companion';
import type { AiMediaDefaults } from '../api/ai';
import { ApiError } from '../api/errors';
import { formatTime, JobDetail, JobStateBadge, useJob } from '../components/JobView';
import { Dialog, Field, Fields, Notice, Panel, type Tone } from '../components/ui';
import { useAnalysis } from '../state/analysis';
import { useConnection } from '../state/connection';
import { useNavigate } from '../state/navigation';
import { RerunDialog } from './HistorySection';

/** null media overrides use the global default (GET /ai/status `media`). */
const EMPTY: PromptDraft = { name: '', text: '', photos: null, video: null, frames: null };

function draftOf(p: Prompt): PromptDraft {
  return { name: p.name, text: p.text, photos: p.photos, video: p.video, frames: p.frames };
}

function sameDraft(a: PromptDraft, b: PromptDraft): boolean {
  return a.name === b.name && a.text === b.text && a.photos === b.photos && a.video === b.video && a.frames === b.frames;
}

/** What a prompt sends: its overrides over the global default (unknown until /ai/status loads). */
export function mediaRule(d: Pick<PromptDraft, 'photos' | 'video' | 'frames'>, defaults: AiMediaDefaults | null = null): string {
  const photos = d.photos ?? defaults?.photos ?? null;
  const video = d.video ?? defaults?.video ?? null;
  const frames = d.frames ?? defaults?.frames ?? null;
  if (photos === null || video === null || frames === null) return 'the default media';
  const parts: string[] = [];
  if (photos > 0) parts.push(`the latest ${photos === 1 ? 'photo' : `${photos} photos`}`);
  if (video) parts.push(`the latest video (up to ${frames} frames)`);
  return parts.length ? parts.join(' and ') : 'no media (text only)';
}

const range = (min: number, max: number) => Array.from({ length: max - min + 1 }, (_, i) => min + i);

/**
 * Prompt Studio: the prompt profiles the gateway keeps. The active one is
 * used for the glasses' encoder long press and preselected here; each run
 * stores a snapshot of the exact text it sent.
 */
export function PromptSection() {
  const { ai, aiError } = useAnalysis();
  const navigate = useNavigate();
  const [list, setList] = useState<PromptList | null>(null);
  const [loadError, setLoadError] = useState<string | null>(null);
  const [selectedId, setSelectedId] = useState<string | null>(null);
  const [creating, setCreating] = useState(false);
  const [draft, setDraft] = useState<PromptDraft>(EMPTY);
  const [busy, setBusy] = useState<string | null>(null);
  const [message, setMessage] = useState<{ tone: Tone; text: string } | null>(null);
  const [confirmDelete, setConfirmDelete] = useState(false);

  const reload = useCallback(async () => {
    try {
      const l = await listPrompts();
      setList(l);
      setLoadError(null);
      setSelectedId((id) => (id && l.prompts.some((p) => p.id === id) ? id : l.activeId));
    } catch (err) {
      setLoadError(err instanceof ApiError ? err.message : 'The prompts could not be loaded.');
    }
  }, []);
  useEffect(() => {
    void reload();
  }, [reload]);

  const selected = list?.prompts.find((p) => p.id === selectedId) ?? null;
  useEffect(() => {
    if (selected && !creating) setDraft(draftOf(selected));
    // Only when another prompt is chosen or the saved one changes.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [selected?.id, selected?.updatedAt, creating]);

  const dirty = creating ? draft.name.trim() !== '' || draft.text.trim() !== '' : selected ? !sameDraft(draft, draftOf(selected)) : false;
  const valid = draft.name.trim() !== '' && draft.text.trim() !== '' && draft.name.length <= PROMPT_LIMITS.name && draft.text.length <= PROMPT_LIMITS.text;

  const run = async (what: string, work: () => Promise<void>) => {
    setBusy(what);
    setMessage(null);
    try {
      await work();
    } catch (err) {
      setMessage({ tone: 'bad', text: err instanceof ApiError ? err.message : 'That did not work.' });
    } finally {
      setBusy(null);
    }
  };

  const save = () =>
    run('save', async () => {
      const clean = { ...draft, name: draft.name.trim(), text: draft.text.trim() };
      if (creating) {
        const p = await createPrompt(clean);
        setCreating(false);
        await reload();
        setSelectedId(p.id);
        setMessage({ tone: 'ok', text: `“${p.name}” was created.` });
      } else if (selected) {
        const p = await updatePrompt(selected.id, clean);
        await reload();
        setMessage({ tone: 'ok', text: `“${p.name}” was saved.` });
      }
    });

  const choose = (id: string) => {
    if (dirty && !window.confirm('Discard the unsaved changes to this prompt?')) return;
    setCreating(false);
    setConfirmDelete(false);
    setMessage(null);
    setSelectedId(id);
  };

  const startNew = () => {
    if (dirty && !window.confirm('Discard the unsaved changes to this prompt?')) return;
    setCreating(true);
    setConfirmDelete(false);
    setMessage(null);
    setDraft(EMPTY);
  };

  const isActive = selected?.id === list?.activeId;
  const isDefault = selected?.id === list?.defaultId;
  const canDelete = !!selected && !isDefault && (list?.prompts.length ?? 0) > 1;
  const active = ai?.providers[0] ?? null;
  const defaults = ai?.media ?? null;
  const videoOn = draft.video ?? defaults?.video ?? true;

  return (
    <div className="section-stack">
      <Panel
        title="AI provider"
        id="ai-in-use"
        actions={
          <button type="button" className="btn btn-small" onClick={() => navigate('settings', 'ai-provider')}>
            Change in Connection &amp; AI Settings
          </button>
        }
      >
        {ai && active ? (
          <>
            <p className="provider-line">
              <strong>{active.label}</strong> · <span className="mono">{ai.model}</span>{' '}
              <span className={ai.configured ? 'tone-ok' : 'tone-warn'}>{ai.configured ? '· key configured' : '· no API key'}</span>
              {active.test ? (
                <span className={active.test.ok ? 'tone-ok' : 'tone-bad'}> · last test {active.test.ok ? 'passed' : 'failed'}</span>
              ) : null}
            </p>
            <p className="hint">
              Runs send the selected photos, video frames and the prompt through this computer to {active.company}, an external service, billed to
              your API key.
            </p>
            {!ai.configured ? <Notice tone="warn">No API key is saved for {active.label}. Add one in Connection &amp; AI Settings → Google Gemini.</Notice> : null}
          </>
        ) : aiError ? (
          <Notice tone="bad">{aiError}</Notice>
        ) : (
          <p className="hint">Loading…</p>
        )}
      </Panel>

      <Panel
        title="Prompts"
        id="prompts"
        actions={
          <button type="button" className="btn" onClick={startNew} disabled={busy !== null}>
            New prompt
          </button>
        }
      >
        {loadError ? <Notice tone="bad">{loadError}</Notice> : null}
        {!list && !loadError ? <p className="hint">Loading…</p> : null}
        {list ? (
          <div className="studio">
            <ul className="prompt-list" aria-label="Prompt profiles">
              {list.prompts.map((p) => (
                <li key={p.id}>
                  <button
                    type="button"
                    className={`prompt-item${p.id === selectedId && !creating ? ' prompt-item-on' : ''}`}
                    aria-pressed={p.id === selectedId && !creating}
                    onClick={() => choose(p.id)}
                  >
                    <span className="prompt-name">{p.name}</span>
                    <span className="row wrap prompt-tags">
                      {p.id === list.activeId ? <span className="badge badge-ok">Active</span> : null}
                      {p.id === list.defaultId ? <span className="badge badge-info">Default</span> : null}
                      {p.builtIn ? <span className="tag">built-in</span> : null}
                    </span>
                  </button>
                </li>
              ))}
            </ul>

            <form
              className="stack prompt-editor"
              aria-label={creating ? 'New prompt' : `Edit ${selected?.name ?? 'prompt'}`}
              onSubmit={(e) => {
                e.preventDefault();
                if (valid && dirty) void save();
              }}
            >
              <h3 className="h3">{creating ? 'New prompt' : selected?.name ?? 'Prompt'}</h3>
              <label className="label" htmlFor="prompt-name">
                Name
              </label>
              <input
                id="prompt-name"
                className="input"
                value={draft.name}
                maxLength={PROMPT_LIMITS.name}
                onChange={(e) => setDraft({ ...draft, name: e.target.value })}
              />
              <label className="label" htmlFor="prompt-body">
                Prompt text
              </label>
              <textarea
                id="prompt-body"
                className="input textarea"
                rows={6}
                value={draft.text}
                maxLength={PROMPT_LIMITS.text}
                onChange={(e) => setDraft({ ...draft, text: e.target.value })}
              />
              <p className="sub">
                {draft.text.length} / {PROMPT_LIMITS.text} characters
              </p>
              <fieldset className="fieldset">
                <legend>Media sent with this prompt</legend>
                <div className="row wrap">
                  <label className="inline-label">
                    Latest photos
                    <select
                      className="input input-narrow"
                      value={draft.photos ?? ''}
                      onChange={(e) => setDraft({ ...draft, photos: e.target.value === '' ? null : Number(e.target.value) })}
                    >
                      <option value="">Default{defaults ? ` (${defaults.photos})` : ''}</option>
                      {range(0, PROMPT_LIMITS.photosMax).map((n) => (
                        <option key={n} value={n}>
                          {n}
                        </option>
                      ))}
                    </select>
                  </label>
                  <label className="inline-label">
                    Latest video
                    <select
                      className="input input-narrow"
                      value={draft.video === null ? '' : draft.video ? 'yes' : 'no'}
                      onChange={(e) => setDraft({ ...draft, video: e.target.value === '' ? null : e.target.value === 'yes' })}
                    >
                      <option value="">Default{defaults ? ` (${defaults.video ? 'Yes' : 'No'})` : ''}</option>
                      <option value="yes">Yes</option>
                      <option value="no">No</option>
                    </select>
                  </label>
                  <label className="inline-label">
                    Video frames
                    <select
                      className="input input-narrow"
                      disabled={!videoOn}
                      value={draft.frames ?? ''}
                      onChange={(e) => setDraft({ ...draft, frames: e.target.value === '' ? null : Number(e.target.value) })}
                    >
                      <option value="">Default{defaults ? ` (${defaults.frames})` : ''}</option>
                      {range(PROMPT_LIMITS.framesMin, PROMPT_LIMITS.framesMax).map((n) => (
                        <option key={n} value={n}>
                          {n}
                        </option>
                      ))}
                    </select>
                  </label>
                </div>
                <p className="hint">
                  Sends {mediaRule(draft, defaults)} from the Mac library. “Default” uses the gateway’s global media default. Video frames are taken evenly across the clip, in time order; sound is not analyzed.
                </p>
              </fieldset>
              <div className="row wrap">
                <button type="submit" className="btn btn-primary" disabled={!valid || !dirty || busy !== null}>
                  {busy === 'save' ? 'Saving…' : creating ? 'Create prompt' : 'Save changes'}
                </button>
                {creating ? (
                  <button type="button" className="btn btn-ghost" onClick={() => setCreating(false)}>
                    Cancel
                  </button>
                ) : selected ? (
                  <>
                    <button type="button" className="btn" disabled={busy !== null || isActive} onClick={() => void run('active', async () => setList(await setActivePrompt(selected.id)))}>
                      {isActive ? 'Active' : 'Set active'}
                    </button>
                    <button type="button" className="btn" disabled={busy !== null || isDefault} onClick={() => void run('default', async () => setList(await setDefaultPrompt(selected.id)))}>
                      {isDefault ? 'Default' : 'Set default'}
                    </button>
                    <button
                      type="button"
                      className="btn"
                      disabled={busy !== null}
                      onClick={() =>
                        void run('duplicate', async () => {
                          const copy = await duplicatePrompt(selected.id);
                          await reload();
                          setSelectedId(copy.id);
                          setMessage({ tone: 'ok', text: `Duplicated as “${copy.name}”.` });
                        })
                      }
                    >
                      Duplicate
                    </button>
                    {selected.builtIn ? (
                      <button
                        type="button"
                        className="btn btn-ghost"
                        disabled={busy !== null}
                        onClick={() =>
                          void run('reset', async () => {
                            await resetPrompt(selected.id);
                            await reload();
                            setMessage({ tone: 'ok', text: `“${selected.name}” was reset to its built-in text.` });
                          })
                        }
                      >
                        Reset to built-in
                      </button>
                    ) : null}
                    <button
                      type="button"
                      className="btn btn-ghost"
                      disabled={busy !== null || !canDelete}
                      title={canDelete ? undefined : isDefault ? 'The default prompt cannot be deleted; make another one the default first.' : 'The last prompt cannot be deleted.'}
                      onClick={() => setConfirmDelete(true)}
                    >
                      Delete
                    </button>
                  </>
                ) : null}
              </div>
              {selected && !creating ? (
                <p className="hint">
                  {isActive ? 'Active: used for the encoder long press on the glasses. ' : ''}
                  {isDefault ? 'Default: becomes active when the active prompt is deleted. ' : ''}
                  Last changed {formatTime(selected.updatedAt)}.
                </p>
              ) : null}
              {message ? <Notice tone={message.tone}>{message.text}</Notice> : null}
            </form>
          </div>
        ) : null}
        {list?.restorable?.length ? (
          <div className="stack restorable">
            <h3 className="h3">Deleted built-in prompts</h3>
            <p className="hint">A deleted built-in prompt stays deleted, also after a restart, until you restore it here (with its original text).</p>
            <ul className="plain-list">
              {list.restorable.map((r) => (
                <li key={r.id} className="row wrap">
                  <span>{r.name}</span>
                  <button
                    type="button"
                    className="btn btn-small"
                    disabled={busy !== null}
                    onClick={() =>
                      void run('restore', async () => {
                        const p = await resetPrompt(r.id);
                        setCreating(false);
                        await reload();
                        setSelectedId(p.id);
                        setMessage({ tone: 'ok', text: `“${p.name}” was restored.` });
                      })
                    }
                  >
                    Restore
                  </button>
                </li>
              ))}
            </ul>
          </div>
        ) : null}
      </Panel>

      <Dialog open={confirmDelete && !!selected} onClose={() => setConfirmDelete(false)} title="Delete this prompt?">
        {selected ? (
          <div className="stack">
            <p>
              “{selected.name}” is removed from Prompt Studio. Past runs in AI History keep their own copy of the text.
              {isActive ? ' The default prompt becomes active.' : ''}
              {selected.builtIn ? ' It is a built-in prompt: it stays deleted until you restore it under “Deleted built-in prompts”.' : ''}
            </p>
            <div className="row wrap">
              <button
                type="button"
                className="btn btn-danger"
                disabled={busy !== null}
                onClick={() =>
                  void run('delete', async () => {
                    const l = await deletePrompt(selected.id);
                    setConfirmDelete(false);
                    setList(l);
                    setSelectedId(l.activeId);
                    setMessage({ tone: 'ok', text: `“${selected.name}” was deleted.` });
                  })
                }
              >
                Delete prompt
              </button>
              <button type="button" className="btn" onClick={() => setConfirmDelete(false)}>
                Keep it
              </button>
            </div>
          </div>
        ) : null}
      </Dialog>

      {selected && !creating ? <RunPanel prompt={selected} dirty={dirty} /> : null}
      {selected && !creating ? <PromptExecutions promptId={selected.id} /> : null}
    </div>
  );
}

/** Preview exactly what would be sent, then run it as a job and follow its progress. */
function RunPanel({ prompt, dirty }: { prompt: Prompt; dirty: boolean }) {
  const conn = useConnection();
  const { ai, acknowledged, setFocusJobId } = useAnalysis();
  const navigate = useNavigate();
  const [preview, setPreview] = useState<PromptPreview | null>(null);
  const [previewError, setPreviewError] = useState<string | null>(null);
  const [loading, setLoading] = useState(false);
  const [confirm, setConfirm] = useState(false);
  const [understood, setUnderstood] = useState(false);
  const [deliver, setDeliver] = useState(false);
  const [jobId, setJobId] = useState<string | null>(null);
  const [startError, setStartError] = useState<string | null>(null);
  const [starting, setStarting] = useState(false);
  const [rerunOf, setRerunOf] = useState<Job | null>(null);
  const tracked = useJob(jobId);
  const active = ai?.providers[0] ?? null;
  const onWifi = conn.phase === 'connected' && conn.transport === 'wifi';

  useEffect(() => {
    setPreview(null);
    setPreviewError(null);
  }, [prompt.id, prompt.updatedAt]);
  useEffect(() => {
    setDeliver(onWifi);
  }, [onWifi]);

  const loadPreview = async () => {
    setLoading(true);
    setPreviewError(null);
    try {
      const p = await previewPrompt(prompt.id);
      setPreview(p);
      return p;
    } catch (err) {
      setPreviewError(err instanceof ApiError ? err.message : 'The preview could not be built.');
      return null;
    } finally {
      setLoading(false);
    }
  };

  const ask = async () => {
    setStartError(null);
    // Always fresh: the library, the manual selection and the defaults may have changed since the last preview.
    const p = await loadPreview();
    if (!p) return;
    setUnderstood(active ? acknowledged.has(active.id) : false);
    setConfirm(true);
  };

  const start = async () => {
    if (!active || !ai) return;
    setConfirm(false);
    acknowledged.add(active.id);
    setStarting(true);
    setStartError(null);
    try {
      const job = await createJob({ promptId: prompt.id, model: ai.model, deliverToGlasses: deliver });
      setJobId(job.id);
    } catch (err) {
      setStartError(err instanceof ApiError ? err.message : 'The run could not be started.');
    } finally {
      setStarting(false);
    }
  };

  return (
    <Panel title={`Run “${prompt.name}”`} id="run">
      {dirty ? <Notice tone="warn">This prompt has unsaved changes. Runs use the saved version; save first to run the edited text.</Notice> : null}
      <p className="hint">Sends {mediaRule(prompt, ai?.media ?? null)} with the saved prompt text.</p>
      <div className="row wrap">
        <button type="button" className="btn" disabled={loading} onClick={() => void loadPreview()}>
          {loading ? 'Building preview…' : 'Preview what will be sent'}
        </button>
        <label className="check">
          <input type="checkbox" checked={deliver} disabled={!onWifi} onChange={(e) => setDeliver(e.target.checked)} />
          Show the answer on the glasses
        </label>
        <button type="button" className="btn btn-primary" disabled={!ai?.configured || starting || loading} onClick={() => void ask()}>
          {starting ? 'Starting…' : active ? `Run with ${active.label}` : 'Run'}
        </button>
      </div>
      {!onWifi ? <p className="hint">The answer can be shown on the glasses while they are connected over Wi-Fi.</p> : null}
      {previewError ? <Notice tone="bad">{previewError}</Notice> : null}
      {preview ? <PreviewView preview={preview} /> : null}
      {startError ? <Notice tone="bad">{startError}</Notice> : null}
      {tracked.error && !tracked.job ? <Notice tone="bad">{tracked.error}</Notice> : null}
      {tracked.job ? (
        <div className="stack">
          <JobDetail job={tracked.job} onRerun={setRerunOf} onChanged={() => tracked.refresh()} />
          <button
            type="button"
            className="link-button"
            onClick={() => {
              setFocusJobId(tracked.job?.id ?? null);
              navigate('history');
            }}
          >
            Open in AI History
          </button>
        </div>
      ) : null}

      <Dialog open={confirm && preview !== null && active !== null} onClose={() => setConfirm(false)} title={`Send to ${active?.company ?? 'the provider'}?`}>
        {preview && active && ai ? (
          <div className="stack">
            {!acknowledged.has(active.id) ? (
              <Notice tone="warn">
                This is the first request to {active.label} from this page. {active.company} receives the media listed below and the prompt, processes
                them under its own terms, and bills your API key’s account.
              </Notice>
            ) : null}
            <Fields>
              <Field label="Provider">{active.label}</Field>
              <Field label="Model">
                <span className="mono">{ai.model}</span>
              </Field>
              <Field label="Prompt">{prompt.name}</Field>
              <Field label="Media">{preview.media.length ? preview.media.map((m) => `${m.name}${m.frames ? ` (${m.frames} frames)` : ''}`).join(', ') : 'none (text only)'}</Field>
              <Field label="Glasses">{deliver ? 'The answer is shown on the OLED' : 'Not shown on the glasses'}</Field>
            </Fields>
            {preview.problems.length ? <Notice tone="warn">{preview.problems.join(' ')}</Notice> : null}
            {!acknowledged.has(active.id) ? (
              <label className="check">
                <input type="checkbox" checked={understood} onChange={(e) => setUnderstood(e.target.checked)} />I understand that this is sent to {active.company}.
              </label>
            ) : null}
            <div className="row wrap">
              <button type="button" className="btn btn-primary" disabled={!understood} onClick={() => void start()}>
                Send to {active.label}
              </button>
              <button type="button" className="btn" onClick={() => setConfirm(false)}>
                Cancel
              </button>
            </div>
          </div>
        ) : null}
      </Dialog>
      <RerunDialog
        job={rerunOf}
        onClose={() => setRerunOf(null)}
        onStarted={(j) => {
          setRerunOf(null);
          setJobId(j.id);
        }}
      />
    </Panel>
  );
}

const SOURCE_TEXT: Record<string, string> = {
  manual: 'the manual selection from the Media Library (used once, then cleared)',
  profile: 'this prompt’s own media settings',
  default: 'the global default media (Connection & AI Settings)',
  request: 'the items chosen for this run',
  rerun: 'the media of the original job',
};

function PreviewView({ preview }: { preview: PromptPreview }) {
  return (
    <div className="stack preview" role="region" aria-label="Preview">
      <p className="sub">
        Media chosen by {SOURCE_TEXT[preview.selectionSource] ?? preview.selectionSource}: {preview.mediaRule.photos} latest photo{preview.mediaRule.photos === 1 ? '' : 's'}
        {preview.mediaRule.video ? `, the latest video (${preview.mediaRule.frames} frames)` : ', no video'}
        {preview.selectionSource === 'manual' ? ' (overridden by the selection)' : ''}.
      </p>
      <Fields>
        <Field label="Media">
          {preview.media.length ? (
            <ul className="plain-list">
              {preview.media.map((m) => (
                <li key={m.key}>
                  <span className="mono">{m.name}</span> <span className="sub">({m.kind}{m.frames ? `, ${m.frames} frames` : ''})</span>
                </li>
              ))}
            </ul>
          ) : (
            'none'
          )}
        </Field>
      </Fields>
      {preview.problems.length ? (
        <Notice tone="warn">
          {preview.problems.map((p) => (
            <span key={p} className="block">
              {p}
            </span>
          ))}
        </Notice>
      ) : null}
      <details className="details" open>
        <summary>Prompt sent (user message)</summary>
        <pre className="prompt-snapshot">{preview.user}</pre>
      </details>
      <details className="details">
        <summary>Instructions sent with it (system)</summary>
        <pre className="prompt-snapshot">{preview.system}</pre>
      </details>
    </div>
  );
}

/** The runs of one prompt, from the newest 100 jobs. */
function PromptExecutions({ promptId }: { promptId: string }) {
  const { setFocusJobId } = useAnalysis();
  const navigate = useNavigate();
  const [jobs, setJobs] = useState<JobSummary[] | null>(null);
  const [error, setError] = useState<string | null>(null);
  const load = useCallback(async () => {
    try {
      const r = await listJobs({ limit: 20, promptId });
      setJobs(r.jobs);
      setError(null);
    } catch (err) {
      setError(err instanceof ApiError ? err.message : 'The runs could not be loaded.');
    }
  }, [promptId]);
  useEffect(() => {
    void load();
  }, [load, promptId]);
  const mine = useMemo(() => (jobs ?? []).filter((j) => j.promptId === promptId), [jobs, promptId]);
  return (
    <Panel
      title="Runs of this prompt"
      id="prompt-runs"
      actions={
        <button type="button" className="btn btn-small" onClick={() => void load()}>
          Refresh
        </button>
      }
    >
      {error ? <Notice tone="bad">{error}</Notice> : null}
      {jobs && mine.length === 0 ? <p className="hint">No runs of this prompt yet.</p> : null}
      {mine.length ? (
        <ul className="list">
          {mine.map((j) => (
            <li key={j.id} className="list-row">
              <button
                type="button"
                className="row-button row wrap"
                onClick={() => {
                  setFocusJobId(j.id);
                  navigate('history');
                }}
              >
                <JobStateBadge state={j.state} />
                <span className="sub">
                  {formatTime(j.createdAt)} · {j.trigger} · {j.providerLabel}
                </span>
                {j.summary || j.answerPreview ? <span className="answer-small">{j.summary ?? j.answerPreview}</span> : null}
              </button>
            </li>
          ))}
        </ul>
      ) : null}
    </Panel>
  );
}
