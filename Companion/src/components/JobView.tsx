import { useEffect, useRef, useState } from 'react';
import { cancelJob, getJob, JOB_FLOW, resendJob, jobFinished, type ErrorStage, type Job, type JobState, type JobSummary } from '../api/companion';
import { ApiError } from '../api/errors';
import { formatBytes, formatDuration } from '../lib/format';
import { useAnalysis } from '../state/analysis';
import { useNavigate } from '../state/navigation';
import { Field, Fields, Notice, type Tone } from './ui';

export const STATE_LABELS: Record<JobState, string> = {
  queued: 'Queued',
  waitingMedia: 'Waiting for media',
  running: 'Analyzing',
  delivering: 'Sending to the glasses',
  done: 'Completed',
  failed: 'Failed',
  deliveryFailed: 'Answered, not shown on the glasses',
  cancelled: 'Cancelled',
};

const STAGE_LABELS: Record<ErrorStage, string> = {
  preflight: 'checks before sending (key, glasses, media)',
  media: 'getting the media',
  ai: 'the AI request',
  delivery: 'sending the answer to the glasses',
};

const TRIGGERS: Record<JobSummary['trigger'], string> = {
  glasses: 'encoder long press',
  website: 'website',
  rerun: 'rerun',
  upload: 'uploaded image',
};

export function jobTone(state: JobState): Tone {
  if (state === 'done') return 'ok';
  if (state === 'failed') return 'bad';
  if (state === 'deliveryFailed') return 'warn';
  if (state === 'cancelled') return 'muted';
  return 'info';
}

export function JobStateBadge({ state }: { state: JobState }) {
  return <span className={`badge badge-${jobTone(state)}`}>{STATE_LABELS[state] ?? state}</span>;
}

export function formatTime(at: number | null): string {
  return at ? new Date(at).toLocaleString() : '—';
}

/** The fixed flow, with each step marked done, current or not reached; the error stage when it failed. */
export function JobProgress({ job }: { job: JobSummary }) {
  const reached = new Set(job.history.map((h) => h.state));
  const finished = jobFinished(job.state);
  const flow = job.delivery.requested ? JOB_FLOW : JOB_FLOW.filter((s) => s !== 'delivering');
  // A failed job stopped at the last flow step it reached.
  const failedAt = job.state === 'failed' || job.state === 'deliveryFailed' ? [...flow].reverse().find((s) => reached.has(s)) ?? null : null;
  return (
    <div className="stack">
      <ol className="job-flow" aria-label="Job progress">
        {flow.map((s) => {
          const current = job.state === s && !finished;
          const failed = s === failedAt;
          const done = reached.has(s) && !current && !failed;
          const cls = current ? 'step-current' : failed ? 'step-failed' : done ? 'step-done' : 'step-todo';
          return (
            <li key={s} className={cls} aria-current={current ? 'step' : undefined}>
              {STATE_LABELS[s]}
              <span className="sr-only">{current ? ' (in progress)' : failed ? ' (failed here)' : done ? ' (done)' : ' (not reached)'}</span>
            </li>
          );
        })}
      </ol>
      {job.state === 'failed' || job.state === 'deliveryFailed' ? (
        <Notice tone={job.state === 'failed' ? 'bad' : 'warn'}>
          {job.state === 'failed' ? 'Failed' : 'Not shown on the glasses'}
          {job.errorStage ? ` during ${STAGE_LABELS[job.errorStage] ?? job.errorStage}` : ''}: {job.errorMessage ?? 'no details'}
          {job.errorCode ? <span className="mono sub"> ({job.errorCode})</span> : null}
        </Notice>
      ) : null}
      {job.state === 'cancelled' ? <Notice tone="muted">Cancelled. Nothing more is sent for this job.</Notice> : null}
    </div>
  );
}

/** Polls GET /ai/jobs/:id every second until the job has finished. */
export function useJob(id: string | null, initial: Job | null = null): { job: Job | null; error: string | null; refresh(): void } {
  const [job, setJob] = useState<Job | null>(initial);
  const [error, setError] = useState<string | null>(null);
  const [tick, setTick] = useState(0);
  useEffect(() => {
    setJob((j) => (j && j.id === id ? j : initial && initial.id === id ? initial : null));
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [id]);
  useEffect(() => {
    if (!id) return;
    let stopped = false;
    let timer: ReturnType<typeof setTimeout>;
    const poll = async () => {
      try {
        const j = await getJob(id);
        if (stopped) return;
        setJob(j);
        setError(null);
        if (!jobFinished(j.state)) timer = setTimeout(poll, 1000);
      } catch (err) {
        if (stopped) return;
        setError(err instanceof ApiError ? err.message : 'The job could not be read.');
        timer = setTimeout(poll, 3000);
      }
    };
    void poll();
    return () => {
      stopped = true;
      clearTimeout(timer);
    };
  }, [id, tick]);
  return { job, error, refresh: () => setTick((n) => n + 1) };
}

async function copyText(text: string): Promise<boolean> {
  try {
    await navigator.clipboard.writeText(text);
    return true;
  } catch {
    return false;
  }
}

/** Everything a job recorded: the full answer, the exact prompt snapshot, media, timing, OLED delivery. */
export function JobDetail({ job, onRerun, onChanged }: { job: Job; onRerun?: (job: Job) => void; onChanged?: (job: Job) => void }) {
  const { setFocusMediaKey } = useAnalysis();
  const navigate = useNavigate();
  const [copied, setCopied] = useState<string | null>(null);
  const [busy, setBusy] = useState<'cancel' | 'resend' | null>(null);
  const [error, setError] = useState<string | null>(null);
  const copiedTimer = useRef<ReturnType<typeof setTimeout> | null>(null);
  useEffect(() => () => {
    if (copiedTimer.current) clearTimeout(copiedTimer.current);
  }, []);
  const finished = jobFinished(job.state);

  const copy = async (text: string, what: string) => {
    const ok = await copyText(text);
    setCopied(ok ? `${what} copied.` : 'Copying is not allowed in this browser; select the text instead.');
    if (copiedTimer.current) clearTimeout(copiedTimer.current);
    copiedTimer.current = setTimeout(() => setCopied(null), 3000);
  };

  const act = async (what: 'cancel' | 'resend') => {
    setBusy(what);
    setError(null);
    try {
      onChanged?.(await (what === 'cancel' ? cancelJob(job.id) : resendJob(job.id)));
    } catch (err) {
      setError(err instanceof ApiError ? err.message : what === 'cancel' ? 'Cancelling failed.' : 'Sending to the glasses failed.');
    } finally {
      setBusy(null);
    }
  };

  const took = job.durationMs !== null ? formatDuration(job.durationMs) : job.finishedAt ? formatDuration(job.finishedAt - job.createdAt) : null;
  const openMedia = (key: string) => {
    setFocusMediaKey(key);
    navigate('media');
  };

  return (
    <div className="stack job-detail">
      <div className="row wrap">
        <JobStateBadge state={job.state} />
        <span className="sub">
          {job.providerLabel} · <span className="mono">{job.model}</span>
          {job.modelUsed && job.modelUsed !== job.model ? (
            <>
              {' '}
              · answered by <span className="mono">{job.modelUsed}</span>
            </>
          ) : null}
        </span>
      </div>
      <JobProgress job={job} />

      <section aria-label="Answer" className="stack">
        <h3 className="h3">Answer</h3>
        {job.summary ? (
          <p>
            <strong>{job.summary}</strong>
          </p>
        ) : null}
        {job.answer ? (
          <>
            <div className="answer" tabIndex={0}>
              {job.answer}
            </div>
            {job.cutOff ? <Notice tone="warn">The provider stopped at its output limit: the answer is incomplete.</Notice> : null}
            <div className="row wrap">
              <button type="button" className="btn" onClick={() => void copy(job.answer ?? '', 'Answer')}>
                Copy answer
              </button>
            </div>
          </>
        ) : (
          <p className="hint">{finished ? 'No answer was produced.' : 'Waiting for the answer…'}</p>
        )}
      </section>

      <Fields>
        <Field label="Prompt">{job.promptName}</Field>
        <Field label="Started by">
          {TRIGGERS[job.trigger] ?? job.trigger}
          {job.requestId !== null ? <span className="sub"> · request #{job.requestId}</span> : null}
        </Field>
        <Field label="Media">
          {job.media.length === 0 ? (
            'none (text only)'
          ) : (
            <ul className="plain-list">
              {job.media.map((m, i) => (
                <li key={`${m.name}-${i}`}>
                  {m.key ? (
                    <button type="button" className="link-button mono" onClick={() => openMedia(m.key as string)} title="Open in the Media Library">
                      {m.name}
                    </button>
                  ) : (
                    <span className="mono">{m.name}</span>
                  )}{' '}
                  <span className="sub">({m.kind}, {formatBytes(m.sizeBytes)}{m.frames ? `, ${m.frames.length} frames at ${m.frames.map((f) => `${(f.timeMs / 1000).toFixed(1)} s`).join(', ')}` : ''})</span>
                </li>
              ))}
            </ul>
          )}
        </Field>
        {job.skipped.length ? (
          <Field label="Skipped" tone="warn">
            {job.skipped.map((x) => `${x.name} (${x.reason})`).join(', ')}
          </Field>
        ) : null}
        <Field label="Created">{formatTime(job.createdAt)}</Field>
        <Field label="Finished">
          {formatTime(job.finishedAt)}
          {took ? <span className="sub"> · took {took}</span> : null}
        </Field>
        <Field label="Glasses (OLED)" tone={!job.delivery.requested ? 'muted' : job.delivery.state === 'delivered' ? 'ok' : finished ? 'warn' : 'info'}>
          {!job.delivery.requested
            ? 'Not sent to the glasses'
            : job.delivery.state === 'delivered'
              ? `Shown, ${job.delivery.totalPages} page${job.delivery.totalPages === 1 ? '' : 's'} (scroll with the encoder)`
              : job.delivery.error ?? (finished ? 'Not shown' : 'Pending')}
        </Field>
      </Fields>
      {job.notes.length ? (
        <ul className="plain-list hint">
          {job.notes.map((n) => (
            <li key={n}>{n}</li>
          ))}
        </ul>
      ) : null}

      <details className="details">
        <summary>Exact prompt sent (snapshot)</summary>
        <pre className="prompt-snapshot">{job.promptText}</pre>
        <button type="button" className="btn btn-small" onClick={() => void copy(job.promptText, 'Prompt')}>
          Copy prompt
        </button>
      </details>

      <div className="row wrap">
        {!finished ? (
          <button type="button" className="btn btn-danger" disabled={busy !== null} onClick={() => void act('cancel')}>
            {busy === 'cancel' ? 'Cancelling…' : 'Cancel job'}
          </button>
        ) : null}
        {(job.state === 'deliveryFailed' || job.state === 'done') && job.answer ? (
          <button type="button" className="btn" disabled={busy !== null} onClick={() => void act('resend')}>
            {busy === 'resend' ? 'Sending…' : 'Send to glasses again'}
          </button>
        ) : null}
        {finished && onRerun && job.media.some((m) => m.key) ? (
          <button type="button" className="btn" onClick={() => onRerun(job)}>
            Rerun…
          </button>
        ) : null}
      </div>
      {copied ? <Notice tone="ok">{copied}</Notice> : null}
      {error ? <Notice tone="bad">{error}</Notice> : null}
    </div>
  );
}
