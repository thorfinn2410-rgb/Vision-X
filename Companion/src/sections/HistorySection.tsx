import { useCallback, useEffect, useRef, useState } from 'react';
import { listJobs, rerunJob, type Job, type JobQuery, type JobState, type JobSummary } from '../api/companion';
import { ApiError } from '../api/errors';
import { formatTime, JobDetail, JobStateBadge, useJob } from '../components/JobView';
import { Dialog, Notice, Panel } from '../components/ui';
import { formatDuration } from '../lib/format';
import { usePoll } from '../lib/usePoll';
import { useAnalysis } from '../state/analysis';
import { useDeviceEvents } from '../state/connection';
import { useSectionActive } from '../state/navigation';

const REFRESH_MS = 5_000;
const PAGE = 30;

const STATE_FILTERS: Record<string, { label: string; states: JobState[] }> = {
  '': { label: 'Any', states: [] },
  done: { label: 'Completed', states: ['done'] },
  failed: { label: 'Failed', states: ['failed'] },
  deliveryFailed: { label: 'Not shown on the glasses', states: ['deliveryFailed'] },
  cancelled: { label: 'Cancelled', states: ['cancelled'] },
  active: { label: 'In progress', states: ['queued', 'waitingMedia', 'running', 'delivering'] },
};
const SOURCE_FILTERS: Record<string, { label: string; triggers: Array<JobSummary['trigger']> }> = {
  '': { label: 'Glasses and website', triggers: [] },
  glasses: { label: 'Glasses (encoder long press)', triggers: ['glasses'] },
  website: { label: 'Website (runs, reruns)', triggers: ['website', 'rerun', 'upload'] },
};
const SOURCE_TEXT: Record<JobSummary['trigger'], string> = { glasses: 'glasses', website: 'website', rerun: 'rerun', upload: 'upload' };

/** A local calendar day (yyyy-mm-dd) as ms: its first or its last millisecond. */
function dayBound(day: string, end: boolean): number | null {
  if (!day) return null;
  const [y, m, d] = day.split('-').map(Number);
  if (!y || !m || !d) return null;
  return end ? new Date(y, m - 1, d, 23, 59, 59, 999).getTime() : new Date(y, m - 1, d).getTime();
}

/** How long a job took (or has been running, against `now`). */
export function jobDuration(j: Pick<JobSummary, 'durationMs' | 'createdAt' | 'finishedAt'>, now = Date.now()): string {
  if (j.durationMs !== null && j.durationMs !== undefined) return formatDuration(j.durationMs);
  if (j.finishedAt) return formatDuration(j.finishedAt - j.createdAt);
  return `${formatDuration(Math.max(0, now - j.createdAt))} so far`;
}

/** AI History: every job the gateway ran (glasses and website), newest first, with filters. */
export function HistorySection() {
  const active = useSectionActive();
  const { focusJobId, setFocusJobId } = useAnalysis();
  const [stateFilter, setStateFilter] = useState('');
  const [source, setSource] = useState('');
  const [fromDay, setFromDay] = useState('');
  const [toDay, setToDay] = useState('');
  const [jobs, setJobs] = useState<JobSummary[]>([]);
  const [cursor, setCursor] = useState<string | null>(null);
  const [loaded, setLoaded] = useState(false);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [rerunOf, setRerunOf] = useState<Job | null>(null);
  const selected = useJob(focusJobId);
  const generation = useRef(0);

  const filters = useCallback(
    (): JobQuery => ({
      states: STATE_FILTERS[stateFilter]?.states,
      triggers: SOURCE_FILTERS[source]?.triggers,
      from: dayBound(fromDay, false),
      to: dayBound(toDay, true),
    }),
    [stateFilter, source, fromDay, toDay],
  );

  // The first page, newest first; older pages already loaded below it are kept.
  const refresh = useCallback(async () => {
    const gen = generation.current;
    try {
      const r = await listJobs({ ...filters(), limit: PAGE });
      if (gen !== generation.current) return; // the filters changed meanwhile
      setJobs((old) => {
        const fresh = new Set(r.jobs.map((j) => j.id));
        const oldest = r.jobs[r.jobs.length - 1]?.createdAt ?? 0;
        return [...r.jobs, ...old.filter((j) => !fresh.has(j.id) && r.jobs.length === PAGE && j.createdAt < oldest)];
      });
      setCursor((c) => c ?? r.nextCursor);
      setError(null);
    } catch (err) {
      if (gen === generation.current) setError(err instanceof ApiError ? err.message : 'The history could not be read.');
    } finally {
      if (gen === generation.current) setLoaded(true);
    }
  }, [filters]);

  // New filters: start again from the first page.
  const firstRun = useRef(true);
  useEffect(() => {
    if (firstRun.current) {
      firstRun.current = false; // the poll below loads the first page
      return;
    }
    generation.current += 1;
    setJobs([]);
    setCursor(null);
    setLoaded(false);
    void refresh();
  }, [refresh]);
  usePoll(refresh, REFRESH_MS, active);

  useDeviceEvents((event) => {
    if (active && event.event === 'ANALYZE_MEDIA') void refresh();
  });

  // The selected job's progress also updates its row.
  useEffect(() => {
    const j = selected.job;
    if (j) setJobs((list) => list.map((x) => (x.id === j.id ? { ...x, ...j } : x)));
  }, [selected.job]);

  const older = async () => {
    if (!cursor) return;
    setLoading(true);
    const gen = generation.current;
    try {
      const r = await listJobs({ ...filters(), before: cursor, limit: PAGE });
      if (gen !== generation.current) return;
      setJobs((list) => [...list, ...r.jobs.filter((j) => !list.some((x) => x.id === j.id))]);
      setCursor(r.nextCursor);
    } catch (err) {
      setError(err instanceof ApiError ? err.message : 'Older jobs could not be read.');
    } finally {
      setLoading(false);
    }
  };

  const filtered = Boolean(stateFilter || source || fromDay || toDay);
  const now = Date.now();

  return (
    <div className="section-stack">
      <Panel
        title="AI History"
        id="history"
        actions={
          <button type="button" className="btn" onClick={() => void refresh()}>
            Refresh
          </button>
        }
      >
        <p className="hint">
          Every analysis: encoder long presses on the glasses, Prompt Studio runs and Media Library requests. Each keeps the exact prompt sent, the
          model, the media and the full answer.
        </p>
        <form className="row wrap filters" aria-label="Filter the history" onSubmit={(e) => e.preventDefault()}>
          <label className="inline-label">
            State
            <select className="input" value={stateFilter} onChange={(e) => setStateFilter(e.target.value)}>
              {Object.entries(STATE_FILTERS).map(([id, f]) => (
                <option key={id} value={id}>
                  {f.label}
                </option>
              ))}
            </select>
          </label>
          <label className="inline-label">
            Source
            <select className="input" value={source} onChange={(e) => setSource(e.target.value)}>
              {Object.entries(SOURCE_FILTERS).map(([id, f]) => (
                <option key={id} value={id}>
                  {f.label}
                </option>
              ))}
            </select>
          </label>
          <label className="inline-label">
            From
            <input className="input" type="date" value={fromDay} max={toDay || undefined} onChange={(e) => setFromDay(e.target.value)} />
          </label>
          <label className="inline-label">
            To
            <input className="input" type="date" value={toDay} min={fromDay || undefined} onChange={(e) => setToDay(e.target.value)} />
          </label>
          {filtered ? (
            <button
              type="button"
              className="btn btn-ghost"
              onClick={() => {
                setStateFilter('');
                setSource('');
                setFromDay('');
                setToDay('');
              }}
            >
              Show all
            </button>
          ) : null}
        </form>
        {error ? <Notice tone="bad">{error}</Notice> : null}
        {loaded && jobs.length === 0 && !error ? (
          <p className="hint">{filtered ? 'No analyses match these filters.' : 'No analyses yet. Long-press the encoder on the glasses, or run a prompt in Prompt Studio.'}</p>
        ) : null}
        {jobs.length ? (
          <ul className="list job-list" aria-label="Analyses, newest first">
            {jobs.map((j) => (
              <li key={j.id} className={`list-row list-col${j.id === focusJobId ? ' row-selected' : ''}`}>
                <button type="button" className="row-button" onClick={() => setFocusJobId(j.id)} aria-current={j.id === focusJobId ? 'true' : undefined}>
                  <span className="row wrap">
                    <JobStateBadge state={j.state} />
                    <strong>{j.promptName}</strong>
                    <span className="sub">
                      {formatTime(j.createdAt)} · {SOURCE_TEXT[j.trigger] ?? j.trigger} · took {jobDuration(j, now)} · <span className="mono">{j.modelUsed ?? j.model}</span>
                    </span>
                  </span>
                  {j.summary ? <span className="answer-small">{j.summary}</span> : j.answerPreview ? <span className="answer-small">{j.answerPreview}</span> : null}
                  <span className="sub">
                    {j.media.length ? j.media.map((m) => m.name).join(', ') : 'no media'}
                    {j.delivery.state === 'delivered' ? ' · shown on the glasses' : ''}
                  </span>
                  {j.errorMessage && (j.state === 'failed' || j.state === 'deliveryFailed') ? <span className="tone-bad">{j.errorMessage}</span> : null}
                </button>
              </li>
            ))}
          </ul>
        ) : null}
        {cursor ? (
          <button type="button" className="btn" disabled={loading} onClick={() => void older()}>
            {loading ? 'Loading…' : 'Load older'}
          </button>
        ) : null}
      </Panel>

      {focusJobId ? (
        <Panel
          title="Job details"
          id="job-detail"
          actions={
            <button type="button" className="btn btn-ghost" onClick={() => setFocusJobId(null)}>
              Close
            </button>
          }
        >
          {selected.error && !selected.job ? <Notice tone="bad">{selected.error}</Notice> : null}
          {selected.job ? <JobDetail job={selected.job} onRerun={setRerunOf} onChanged={() => selected.refresh()} /> : !selected.error ? <p className="hint">Loading…</p> : null}
        </Panel>
      ) : null}

      <RerunDialog
        job={rerunOf}
        onClose={() => setRerunOf(null)}
        onStarted={(j) => {
          setRerunOf(null);
          setFocusJobId(j.id);
          void refresh();
        }}
      />
    </div>
  );
}

/** Rerun: the same media and prompt snapshot; the model defaults to the original job's (when still offered) and is shown before sending. */
export function RerunDialog({ job, onClose, onStarted }: { job: Job | null; onClose: () => void; onStarted: (job: Job) => void }) {
  const { ai } = useAnalysis();
  const [model, setModel] = useState<string | null>(null);
  const [deliver, setDeliver] = useState(false);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const p = ai?.providers[0] ?? null;
  useEffect(() => {
    if (!job) return;
    // A job from an old provider or a retired model reruns with the selected Gemini model.
    setModel(!p || p.models.some((m) => m.id === job.model) ? job.model : p.model);
    setDeliver(job.delivery.requested);
    setError(null);
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [job]);

  const start = async () => {
    if (!job || !model) return;
    setBusy(true);
    setError(null);
    try {
      onStarted(await rerunJob(job.id, { model, deliverToGlasses: deliver }));
    } catch (err) {
      setError(err instanceof ApiError ? err.message : 'The rerun could not be started.');
    } finally {
      setBusy(false);
    }
  };

  return (
    <Dialog open={job !== null} onClose={onClose} title="Rerun this analysis">
      {job ? (
        <div className="stack">
          <Notice tone="warn">
            This calls {p?.label ?? 'Google Gemini'} again: the same media and the same prompt snapshot (“{job.promptName}”) are sent to{' '}
            {p?.company ?? 'Google'} once more and billed to your API key again.
          </Notice>
          <label className="label" htmlFor="rerun-model">
            Model
          </label>
          <select id="rerun-model" className="input" value={model ?? ''} onChange={(e) => setModel(e.target.value)}>
            {(p?.models ?? [{ id: job.model, label: job.model, note: '' }]).map((m) => (
              <option key={m.id} value={m.id}>
                {m.label} ({m.id})
              </option>
            ))}
          </select>
          <label className="check">
            <input type="checkbox" checked={deliver} onChange={(e) => setDeliver(e.target.checked)} />
            Show the answer on the glasses
          </label>
          <p className="sub">
            Will use {p?.label ?? 'Google Gemini'} · <span className="mono">{model}</span>
            {model !== job.model ? ' (different from the original job)' : ' (same as the original job)'}
          </p>
          {error ? <Notice tone="bad">{error}</Notice> : null}
          <div className="row wrap">
            <button type="button" className="btn btn-primary" disabled={busy || !model} onClick={() => void start()}>
              {busy ? 'Starting…' : `Call ${p?.label ?? 'Google Gemini'} again`}
            </button>
            <button type="button" className="btn btn-ghost" onClick={onClose}>
              Cancel
            </button>
          </div>
        </div>
      ) : null}
    </Dialog>
  );
}
