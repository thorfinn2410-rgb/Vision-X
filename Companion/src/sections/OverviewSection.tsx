import { useState } from 'react';
import { cancelJob, dismissAiNotices, refreshAiStatuses, type GatewayDeviceStatus, type JobSummary, type Overview } from '../api/companion';
import { ApiError, GATEWAY_DOWN_MESSAGE } from '../api/errors';
import { LIMITS, type DeviceStatus } from '../api/types';
import { describeConnection } from '../components/ConnectionPill';
import { JobStateBadge, STATE_LABELS } from '../components/JobView';
import { Dot, Field, Fields, Notice, Panel, type Tone } from '../components/ui';
import { ago, formatBytes, formatDuration, formatSeconds } from '../lib/format';
import { useAnalysis } from '../state/analysis';
import { useConnection, useDeviceEvents, useManager } from '../state/connection';
import { useNavigate, type SectionId } from '../state/navigation';
import { useGatewayStatus } from '../state/status';
import type { ConnectionState } from '../transport/ConnectionManager';

const VIDEO_LENGTHS = [5_000, 10_000, 20_000, 30_000];

/**
 * Overview: separate status rows (never one merged "OK"), the glasses, the
 * sync queue, the current AI job, alerts and quick capture. The gateway
 * overview is read every 3 s while this section is shown.
 */
export function OverviewSection() {
  const conn = useConnection();
  const gw = useGatewayStatus();
  const navigate = useNavigate();
  const connected = conn.phase === 'connected' && conn.status !== null;
  return (
    <div className="section-stack">
      <Alerts />
      <StatusRows />
      {!connected ? (
        <Panel title="Glasses" id="device">
          <Notice tone={conn.phase === 'needsPairing' ? 'warn' : 'info'}>
            {conn.phase === 'needsPairing'
              ? `Found ${conn.info?.name ?? 'VisionX'} at ${conn.address}: pair it with the code the glasses show.`
              : 'This page is not connected to the glasses.'}
          </Notice>
          <div className="row wrap">
            <button type="button" className="btn btn-primary" onClick={() => navigate('settings', 'pairing')}>
              {conn.phase === 'needsPairing' ? 'Pair the glasses' : 'Connect the glasses'}
            </button>
          </div>
          {gw.overview?.device.status ? <GatewayDeviceFields overview={gw.overview} status={gw.overview.device.status} /> : null}
        </Panel>
      ) : (
        <DeviceCard />
      )}
      <SyncQueue />
      <CurrentJob />
      {connected && conn.status ? (
        <CaptureControls status={conn.status} />
      ) : (
        <Panel title="Quick capture" id="quick">
          <p className="hint">Photo and video controls appear once this page is paired with the glasses.</p>
        </Panel>
      )}
    </div>
  );
}

interface Row {
  id: string;
  label: string;
  tone: Tone;
  text: string;
  /** When this state was last checked or changed; null = not yet. */
  at: number | null;
  ageLabel?: string;
  go?: { section: SectionId; anchor?: string; label: string };
}

const TONE_WORD: Record<Tone, string> = { ok: 'OK', warn: 'needs attention', bad: 'problem', info: 'in progress', muted: 'unknown' };

/** "Head: detail." with one final full stop, whether or not the detail brings its own. */
const withDetail = (head: string, detail: string | null | undefined) => `${head}${detail ? `: ${detail.replace(/[.\s]+$/, '')}` : ''}.`;

/** The status rows, each from its own source with its own age. Exported for tests. */
export function statusRows(conn: ConnectionState, checked: boolean, healthy: boolean, o: Overview | null): Row[] {
  if (!checked) return [];
  if (!healthy) {
    return [
      { id: 'gateway', label: 'Local server', tone: 'bad', text: `Not answering. ${GATEWAY_DOWN_MESSAGE}`, at: null },
      ...['Glasses', 'Media sync', 'Internet', 'Google Gemini', 'API key', 'Current job'].map((label) => ({
        id: label,
        label,
        tone: 'muted' as Tone,
        text: 'Unknown while the local server is not running.',
        at: null,
      })),
    ];
  }
  if (!o) return [{ id: 'gateway', label: 'Local server', tone: 'warn', text: 'Running, but its overview could not be read. Retrying.', at: null }];
  const rows: Row[] = [];
  const d = o.device;
  const a = o.deviceAuth;
  const tab = conn.phase === 'connected' ? ` This page: connected over ${conn.transport === 'wifi' ? 'Wi-Fi' : 'Bluetooth'}.` : conn.phase === 'needsPairing' ? ' This page: waiting for the pairing code.' : '';
  if (!d.selected) {
    rows.push({ id: 'device', label: 'Glasses', tone: 'warn', text: `No glasses chosen.${tab}`, at: null, go: { section: 'settings', anchor: 'pairing', label: 'Connect' } });
  } else if (d.wrongDevice) {
    rows.push({
      id: 'device',
      label: 'Glasses',
      tone: 'bad',
      text: `Wrong glasses: ${d.host ?? d.address} answers as ${d.wrongDevice.found ?? 'an unknown device'}, but ${d.wrongDevice.expected} is paired. The pairing code is not sent to them.`,
      at: d.wrongDevice.at,
      ageLabel: 'seen',
      go: { section: 'settings', anchor: 'pairing', label: 'Pair these glasses' },
    });
  } else if (d.reachable === false) {
    rows.push({ id: 'device', label: 'Glasses', tone: 'bad', text: `${withDetail(`${d.host ?? d.address} not answering`, d.error)}${tab}`, at: d.lastCheckedAt, ageLabel: 'checked' });
  } else if (a.state === 'live') {
    rows.push({ id: 'device', label: 'Glasses', tone: 'ok', text: `${d.host ?? d.address}: connected, live events${a.remembered ? ', pairing remembered' : ''}.${tab}`, at: a.lastLiveAt, ageLabel: 'live since' });
  } else if (a.state === 'authFailed') {
    rows.push({ id: 'device', label: 'Glasses', tone: 'bad', text: 'The glasses refused the pairing code (it was changed on the glasses?).', at: d.lastCheckedAt, ageLabel: 'checked', go: { section: 'settings', anchor: 'pairing', label: 'Pair again' } });
  } else if (!a.paired) {
    rows.push({ id: 'device', label: 'Glasses', tone: 'warn', text: `${d.host ?? d.address} found, not paired.${tab}`, at: d.lastCheckedAt, ageLabel: 'checked', go: { section: 'settings', anchor: 'pairing', label: 'Pair' } });
  } else {
    rows.push({ id: 'device', label: 'Glasses', tone: a.state === 'retrying' ? 'warn' : 'info', text: `${d.host ?? d.address}: ${a.state}${a.reconnects ? `, ${a.reconnects} reconnects` : ''}${a.lastError ? ` (${a.lastError})` : ''}.${tab}`, at: d.lastCheckedAt, ageLabel: 'checked' });
  }

  const l = o.library;
  const q = l.queue;
  const busy = q ? q.pending + q.downloading + q.verifying : l.pending;
  const pause = l.paused === 'recording' ? 'paused while the glasses record' : l.paused === 'wrongDevice' ? 'paused: wrong glasses' : l.paused === 'notConnected' ? 'waiting for the glasses' : null;
  rows.push({
    id: 'sync',
    label: 'Media sync',
    tone: l.lowSpace ? 'bad' : l.lastError || l.failed ? 'warn' : busy || l.syncing ? 'info' : pause ? 'muted' : 'ok',
    text: l.lowSpace
      ? 'Stopped: this Mac is low on space.'
      : `${busy ? `${busy} file${busy === 1 ? '' : 's'} to copy` : 'Up to date'}${l.failed ? `, ${l.failed} failed` : ''}${pause ? `, ${pause}` : ''}${l.lastError ? `. Last problem: ${l.lastError}` : ''}.`,
    at: l.lastSyncAt,
    ageLabel: 'checked',
    go: l.lowSpace || l.failed || l.lastError ? { section: 'media', label: 'Open Media Library' } : undefined,
  });

  const st = o.ai.statuses;
  if (st) {
    rows.push({
      id: 'internet',
      label: 'Internet',
      tone: st.internet.state === 'ok' ? 'ok' : st.internet.state === 'down' ? 'bad' : 'muted',
      text: st.internet.state === 'ok' ? 'Reachable from this computer.' : st.internet.state === 'down' ? withDetail('Not reachable', st.internet.error) : 'Not checked yet.',
      at: st.internet.at,
      ageLabel: 'checked',
    });
    rows.push({
      id: 'provider',
      label: 'Google Gemini',
      tone: st.provider.state === 'ok' ? 'ok' : st.provider.state === 'unknown' ? 'muted' : 'bad',
      text:
        st.provider.state === 'ok'
          ? 'Answering.'
          : st.provider.state === 'unavailable'
            ? withDetail(`Unavailable${st.provider.httpStatus ? ` (HTTP ${st.provider.httpStatus})` : ''}`, st.provider.error)
            : st.provider.state === 'unreachable'
              ? withDetail('Not reachable', st.provider.error)
              : 'Not checked yet.',
      at: st.provider.at,
      ageLabel: 'checked',
    });
    const auth = st.auth;
    rows.push({
      id: 'auth',
      label: 'API key',
      tone: auth.state === 'ok' ? 'ok' : auth.state === 'noKey' ? 'warn' : auth.state === 'failed' || auth.state === 'error' ? 'bad' : auth.state === 'checking' ? 'info' : 'muted',
      text:
        auth.state === 'ok'
          ? `Accepted${auth.model ? ` for ${auth.model}` : ''}.`
          : auth.state === 'noKey'
            ? 'No Gemini API key saved.'
            : auth.state === 'failed'
              ? withDetail('Rejected', auth.message)
              : auth.state === 'error'
                ? withDetail('Could not be checked', auth.message)
                : auth.state === 'checking'
                  ? 'Checking…'
                  : 'Saved, not checked yet.',
      at: auth.at,
      ageLabel: 'checked',
      go: auth.state === 'noKey' || auth.state === 'failed' ? { section: 'settings', anchor: 'ai-provider', label: 'Open AI settings' } : undefined,
    });
  }
  const job = o.jobs.running;
  rows.push({
    id: 'job',
    label: 'Current job',
    tone: job ? 'info' : 'muted',
    text: job ? `${job.promptName}: ${STATE_LABELS[job.state] ?? job.state}${o.jobs.waiting ? `, ${o.jobs.waiting} waiting` : ''}.` : 'None running.',
    at: job ? job.createdAt : null,
    ageLabel: 'started',
    go: job ? { section: 'history', label: 'Open in AI History' } : undefined,
  });
  return rows;
}

function StatusRows() {
  const conn = useConnection();
  const gw = useGatewayStatus();
  const { refreshAi } = useAnalysis();
  const navigate = useNavigate();
  const [checking, setChecking] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const rows = statusRows(conn, gw.checked, gw.health !== null, gw.overview);
  const now = gw.overview?.serverTime ?? Date.now();

  const checkNow = async () => {
    setChecking(true);
    setError(null);
    try {
      if (gw.health) await refreshAiStatuses();
      await Promise.all([gw.refresh(), refreshAi()]);
    } catch (err) {
      setError(err instanceof ApiError ? err.message : 'The checks failed.');
      await gw.refresh();
    } finally {
      setChecking(false);
    }
  };

  return (
    <Panel
      title="Status"
      id="status"
      actions={
        <button type="button" className="btn btn-small" disabled={checking} onClick={() => void checkNow()}>
          {checking ? 'Checking…' : 'Check now'}
        </button>
      }
    >
      {!gw.checked ? <p className="hint">Checking…</p> : null}
      <ul className="layers" aria-label="Status of each part">
        {rows.map((r) => (
          <li key={r.id} className={`layer layer-${r.tone}`} data-row={r.id}>
            <Dot tone={r.tone} />
            <div className="layer-body">
              <strong>{r.label}</strong> <span className="sr-only">({TONE_WORD[r.tone]})</span>
              <span className="layer-text">{r.text}</span>
              <span className="layer-next">{r.at ? `${r.ageLabel ?? 'checked'} ${ago(now, r.at)}` : r.tone === 'muted' ? '' : 'not checked yet'}</span>
              {r.go ? (
                <button type="button" className="link-button" onClick={() => navigate(r.go!.section, r.go!.anchor)}>
                  {r.go.label}
                </button>
              ) : null}
            </div>
          </li>
        ))}
      </ul>
      {error ? <Notice tone="warn">{error}</Notice> : null}
      {gw.overviewError && gw.health ? <Notice tone="warn">{gw.overviewError}</Notice> : null}
      <p className="hint">Each row is checked on its own: one working part does not mean the others work. Refreshed every 3 s while this page is shown.</p>
    </Panel>
  );
}

/** Alerts: the glasses' problems and the gateway's AI notices (dismissible). */
function Alerts() {
  const conn = useConnection();
  const gw = useGatewayStatus();
  const { refreshAi } = useAnalysis();
  const [error, setError] = useState<string | null>(null);
  const device = conn.phase === 'connected' && conn.status ? deviceAlerts(conn, conn.status) : [];
  const notices = gw.overview?.ai.notices ?? [];
  const keyError = gw.overview?.ai.keyError ?? null;
  if (device.length === 0 && notices.length === 0 && !keyError && !error) return null;

  const dismiss = async () => {
    setError(null);
    try {
      await dismissAiNotices();
      await Promise.all([gw.refresh(), refreshAi()]);
    } catch (err) {
      setError(err instanceof ApiError ? err.message : 'The notices could not be dismissed.');
    }
  };

  return (
    <section className="stack alerts" aria-label="Alerts">
      {device.map((a) => (
        <Notice key={a.text} tone={a.tone}>
          {a.text}
        </Notice>
      ))}
      {keyError ? <Notice tone="bad">{keyError}</Notice> : null}
      {notices.length ? (
        <div className="notice notice-warn alert-notices" role="status">
          <ul className="plain-list">
            {notices.map((n) => (
              <li key={n}>{n}</li>
            ))}
          </ul>
          <button type="button" className="btn btn-small" onClick={() => void dismiss()}>
            Dismiss
          </button>
        </div>
      ) : null}
      {error ? <Notice tone="bad">{error}</Notice> : null}
    </section>
  );
}

function DeviceCard() {
  const conn = useConnection();
  const manager = useManager();
  const gw = useGatewayStatus();
  const navigate = useNavigate();
  const status = conn.status;
  if (!status) return null;
  const link = describeConnection(conn);
  return (
    <Panel
      title="Glasses"
      id="device"
      actions={
        <>
          <button type="button" className="btn btn-small" onClick={() => void manager.reconnect()}>
            Reconnect
          </button>
          <button type="button" className="btn btn-small btn-ghost" onClick={() => navigate('settings', 'pairing')}>
            Connection settings
          </button>
        </>
      }
    >
      <Fields>
        <Field label="This page" tone={link.tone}>
          {link.text}
          {link.detail ? <span className="sub"> · {link.detail}</span> : null}
          <span className="sub"> · {conn.transport === 'wifi' ? 'Wi-Fi (through this computer)' : 'Bluetooth'}</span>
        </Field>
      </Fields>
      <DeviceCardFields overview={gw.overview} status={status} name={conn.info?.name} address={conn.address} statusAt={conn.statusAt} />
    </Panel>
  );
}

/** Name, address, identity, versions and storage, as the glasses report them; battery only if reported (it is not, yet). */
function DeviceCardFields({ overview, status, name, address, statusAt }: { overview: Overview | null; status: DeviceStatus; name?: string; address?: string | null; statusAt?: number | null }) {
  const d = overview?.device;
  const s = status.storage;
  const used = s.totalBytes !== null && s.freeBytes !== null ? s.totalBytes - s.freeBytes : null;
  const rec = status.device.recording;
  const battery = (status as unknown as { battery?: { percent?: number } }).battery;
  return (
    <>
      <Fields>
        <Field label="Name">{name ?? 'VisionX V1'}</Field>
        <Field label="Address">
          <span className="mono">{address ?? d?.host ?? d?.address ?? 'unknown'}</span>
          {d?.address && d.address !== (address ?? d.host) ? <span className="mono sub"> · {d.address}</span> : null}
        </Field>
        <Field label="Device ID">{d?.deviceId ? <span className="mono">{d.deviceId}</span> : <span className="tone-muted">not reported (firmware before 1.5)</span>}</Field>
        <Field label="Firmware">{status.device.firmware}</Field>
        <Field label="API version">
          {status.apiVersion}
          {d?.warning ? <span className="sub tone-warn"> · {d.warning}</span> : null}
        </Field>
        <Field label="State">
          {status.device.state}
          <span className="sub"> · up {formatDuration(status.device.uptimeMs)}</span>
        </Field>
        <Field label="microSD" tone={s.state === 'Ready' ? 'ok' : 'bad'}>
          {s.state === 'Ready' ? `${formatBytes(s.freeBytes)} free of ${formatBytes(s.totalBytes)}${used !== null && s.totalBytes ? ` (${Math.round((used / s.totalBytes) * 100)}% used)` : ''}` : s.state}
          <span className="sub">
            {' '}
            · {s.imageCount ?? '?'} photos, {s.videoCount ?? '?'} videos
          </span>
        </Field>
        {battery?.percent !== undefined ? <Field label="Battery">{battery.percent}%</Field> : null}
        <Field label="Recording" tone={rec?.active ? 'warn' : undefined}>
          {rec?.active ? `Recording · ${formatSeconds(rec.elapsedMs)} of ${formatSeconds(rec.durationMs)}` : 'Not recording'}
        </Field>
      </Fields>
      {statusAt ? <p className="hint">Status from the glasses, {ago(Date.now(), statusAt)}.</p> : null}
    </>
  );
}

/** While this page is not paired: the glasses as the local server last read them (its own connection). */
function GatewayDeviceFields({ overview, status }: { overview: Overview; status: GatewayDeviceStatus }) {
  const d = overview.device;
  const s = status.storage;
  return (
    <>
      <Fields>
        <Field label="Address">
          <span className="mono">{d.host ?? d.address ?? 'unknown'}</span>
        </Field>
        <Field label="Device ID">{d.deviceId ? <span className="mono">{d.deviceId}</span> : <span className="tone-muted">not reported (firmware before 1.5)</span>}</Field>
        <Field label="Firmware">{status.firmware ?? d.firmware ?? 'unknown'}</Field>
        <Field label="API version">{status.apiVersion ?? d.apiVersion ?? 'unknown'}</Field>
        <Field label="State">
          {status.state ?? 'unknown'}
          {status.uptimeMs !== null ? <span className="sub"> · up {formatDuration(status.uptimeMs)}</span> : null}
        </Field>
        {s ? (
          <Field label="microSD" tone={s.state === 'Ready' ? 'ok' : 'bad'}>
            {s.state === 'Ready' ? `${formatBytes(s.freeBytes)} free of ${formatBytes(s.totalBytes)}` : (s.state ?? 'unknown')}
          </Field>
        ) : null}
      </Fields>
      <p className="hint">As the local server last read them, {ago(overview.serverTime, status.at)}.</p>
    </>
  );
}

function SyncQueue() {
  const gw = useGatewayStatus();
  const navigate = useNavigate();
  const l = gw.overview?.library;
  if (!l) return null;
  const q = l.queue ?? { pending: l.pending, downloading: 0, verifying: 0, failed: l.failed, total: l.pending + l.failed };
  const t = l.transfer ?? null;
  const percent = t ? Math.min(100, Math.round((100 * t.bytes) / Math.max(1, t.totalBytes))) : null;
  return (
    <Panel
      title="Media sync"
      id="sync"
      actions={
        <button type="button" className="btn btn-small" onClick={() => navigate('media')}>
          Open Media Library
        </button>
      }
    >
      <dl className="counts" aria-label="Sync queue">
        <div>
          <dt>Waiting</dt>
          <dd>{q.pending}</dd>
        </div>
        <div>
          <dt>Downloading</dt>
          <dd>{q.downloading}</dd>
        </div>
        <div>
          <dt>Verifying</dt>
          <dd>{q.verifying}</dd>
        </div>
        <div>
          <dt>Failed</dt>
          <dd className={q.failed ? 'tone-bad' : undefined}>{q.failed}</dd>
        </div>
        <div>
          <dt>Damaged on card</dt>
          <dd className={l.damaged ? 'tone-warn' : undefined}>{l.damaged ?? 0}</dd>
        </div>
      </dl>
      {t && percent !== null ? (
        <div className="stack">
          <label className="sub" htmlFor="sync-progress">
            {t.state === 'verifying' ? 'Verifying' : 'Copying'} <span className="mono">{t.name}</span>: {formatBytes(t.bytes)} of {formatBytes(t.totalBytes)}
            {t.resumedFrom ? ` (resumed at ${formatBytes(t.resumedFrom)})` : ''}
          </label>
          <progress id="sync-progress" max={100} value={percent}>
            {percent}%
          </progress>
        </div>
      ) : (
        <p className="hint">No file is being copied now.</p>
      )}
      <p className="hint">
        {l.photos} photos and {l.videos} videos on this Mac{l.freeBytes !== null ? ` · ${formatBytes(l.freeBytes)} free` : ''}. The microSD card stays the original.
      </p>
    </Panel>
  );
}

function CurrentJob() {
  const gw = useGatewayStatus();
  const { setFocusJobId } = useAnalysis();
  const navigate = useNavigate();
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const o = gw.overview;
  if (!o) return null;
  const job: JobSummary | null = o.jobs.running;
  const last = o.ai.lastJob;
  const open = (id: string) => {
    setFocusJobId(id);
    navigate('history');
  };
  const cancel = async (id: string) => {
    setBusy(true);
    setError(null);
    try {
      await cancelJob(id);
      await gw.refresh();
    } catch (err) {
      setError(err instanceof ApiError ? err.message : 'Cancelling failed.');
    } finally {
      setBusy(false);
    }
  };
  return (
    <Panel title="AI job" id="current-job">
      {job ? (
        <div className="stack">
          <div className="row wrap">
            <JobStateBadge state={job.state} />
            <strong>{job.promptName}</strong>
            <span className="sub">
              {job.trigger === 'glasses' ? 'from the glasses' : job.trigger === 'rerun' ? 'rerun' : 'from the website'} · running for {formatDuration(Math.max(0, o.serverTime - job.createdAt))}
              {o.jobs.waiting ? ` · ${o.jobs.waiting} waiting` : ''}
            </span>
          </div>
          <div className="row wrap">
            <button type="button" className="btn btn-danger" disabled={busy} onClick={() => void cancel(job.id)}>
              {busy ? 'Cancelling…' : 'Cancel job'}
            </button>
            <button type="button" className="btn btn-ghost" onClick={() => open(job.id)}>
              Open in AI History
            </button>
          </div>
        </div>
      ) : (
        <p className="hint">No AI job is running.</p>
      )}
      {!job && last ? (
        <div className="stack">
          <p className="sub">
            Last: <JobStateBadge state={last.state} /> {last.promptName}, {ago(o.serverTime, last.finishedAt ?? last.createdAt)}
            {last.durationMs !== null ? `, took ${formatDuration(last.durationMs)}` : ''}
          </p>
          {last.summary ? <p className="answer-small">{last.summary}</p> : null}
          {last.errorMessage && (last.state === 'failed' || last.state === 'deliveryFailed') ? <Notice tone={last.state === 'failed' ? 'bad' : 'warn'}>{last.errorMessage}</Notice> : null}
          <button type="button" className="link-button" onClick={() => open(last.id)}>
            Open in AI History
          </button>
        </div>
      ) : null}
      {error ? <Notice tone="bad">{error}</Notice> : null}
    </Panel>
  );
}

/** Problems the glasses or the connection report right now; nothing is shown when all is well. */
export function deviceAlerts(state: ConnectionState, status: DeviceStatus): Array<{ tone: Tone; text: string }> {
  const out: Array<{ tone: Tone; text: string }> = [];
  const age = state.statusAt ? Math.round((Date.now() - state.statusAt) / 1000) : null;
  if (state.statusError) {
    out.push({ tone: 'bad', text: `${state.statusError.message} Showing the last status${age !== null ? ` from ${age} s ago` : ''}. Retrying every 10 s.` });
  }
  if (status.device.state === 'Fault') {
    out.push({ tone: 'bad', text: `Fault: ${status.device.fault || 'unknown reason'}. Press the encoder on the glasses to recover.` });
  }
  if (status.camera.state === 'ModeError') {
    out.push({
      tone: 'bad',
      text: 'The camera could not return to photo size after a recording. Photos are refused until it does; the next capture tries again.',
    });
  } else if (status.camera.state === 'InitFailed') {
    out.push({ tone: 'bad', text: `The camera did not start (${status.camera.lastError}). Check the camera cable, then restart the glasses.` });
  }
  if (status.storage.state !== 'Ready') {
    out.push({ tone: 'warn', text: `microSD card: ${status.storage.state}. Photos and videos cannot be saved until a card is ready.` });
  }
  if (!status.display.panelFound) out.push({ tone: 'warn', text: 'No OLED panel answered on I2C.' });
  if (status.errors.criticals > 0) out.push({ tone: 'bad', text: `${status.errors.criticals} critical error(s) recorded since boot. See Connection & AI Settings → Diagnostics.` });
  if (status.network?.setup && status.network.setup.phase !== 'Off') {
    out.push({ tone: 'info', text: `The glasses’ setup network is ${status.network.setup.phase.toLowerCase()}${status.network.setup.ssid ? ` (${status.network.setup.ssid})` : ''}.` });
  }
  if (state.live === 'retrying') out.push({ tone: 'warn', text: 'Live events are reconnecting; the status still refreshes.' });
  return out;
}

/**
 * Capture and video controls. Success is shown only after the glasses
 * confirm (the HTTP or Bluetooth response, or their events).
 */
function CaptureControls({ status }: { status: DeviceStatus }) {
  const manager = useManager();
  const go = useNavigate();
  const [busy, setBusy] = useState<'capture' | 'start' | 'stop' | null>(null);
  const [message, setMessage] = useState<{ tone: Tone; text: string } | null>(null);
  const [length, setLength] = useState<number>(LIMITS.videoDefaultMs);
  const state = status.device.state;
  const recording = status.device.recording?.active === true || state === 'Recording';
  const idle = state === 'Idle';

  useDeviceEvents((event) => {
    switch (event.event) {
      case 'CAPTURE_COMPLETE': {
        const photo = event.photo as { name?: string } | undefined;
        if (event.source !== 'dashboard') setMessage({ tone: 'ok', text: `The glasses saved ${photo?.name ?? 'a photo'} (${event.source ?? 'device'}).` });
        break;
      }
      case 'CAPTURE_FAILED':
        setMessage({ tone: 'bad', text: `A capture failed on the glasses (${event.stage === 'save' ? 'saving to microSD' : 'camera'}).` });
        break;
      case 'STORAGE_ERROR':
        setMessage({ tone: 'bad', text: 'The microSD card reported an error while saving.' });
        break;
      case 'VIDEO_STARTED':
        setMessage({ tone: 'info', text: `Recording started (${formatSeconds(Number(event.durationMs) || 0)}).` });
        break;
      case 'VIDEO_COMPLETE': {
        const video = event.video as { name?: string; frames?: number; durationMs?: number } | undefined;
        setMessage({ tone: 'ok', text: `Saved ${video?.name ?? 'the video'}: ${video?.frames ?? '?'} frames, ${formatSeconds(video?.durationMs ?? 0)}.` });
        break;
      }
      case 'VIDEO_FAILED':
        setMessage({ tone: 'bad', text: `The recording failed (${event.stage === 'storage' ? 'microSD' : 'camera'}). No video file was kept.` });
        break;
    }
  });

  const run = async (kind: 'capture' | 'start' | 'stop', action: () => Promise<string>) => {
    setBusy(kind);
    setMessage(null);
    try {
      setMessage({ tone: 'ok', text: await action() });
    } catch (err) {
      setMessage({ tone: 'bad', text: (err as ApiError).message });
    } finally {
      setBusy(null);
      void manager.refreshStatus();
    }
  };

  const why = !idle && !recording ? `Not available while the glasses are ${state}.` : null;

  return (
    <Panel title="Quick capture" id="quick">
      <div className="row wrap">
        <button
          type="button"
          className="btn btn-primary"
          disabled={!idle || busy !== null}
          aria-busy={busy === 'capture'}
          onClick={() =>
            void run('capture', async () => {
              const r = await manager.capture();
              return `Saved ${r.photo.name} (${formatBytes(r.photo.sizeBytes)}).`;
            })
          }
        >
          {busy === 'capture' ? 'Taking photo…' : 'Capture photo'}
        </button>
        <label className="inline-label">
          Video length
          <select className="input" value={length} onChange={(e) => setLength(Number(e.target.value))} disabled={recording}>
            {VIDEO_LENGTHS.map((ms) => (
              <option key={ms} value={ms}>
                {ms / 1000} s
              </option>
            ))}
          </select>
        </label>
        <button
          type="button"
          className="btn"
          disabled={!idle || busy !== null}
          onClick={() =>
            void run('start', async () => {
              const r = await manager.startVideo(length);
              return `Recording for up to ${formatSeconds(r.durationMs)}. The glasses save the file when it ends.`;
            })
          }
        >
          {busy === 'start' ? 'Starting…' : 'Start video'}
        </button>
        <button
          type="button"
          className="btn btn-danger"
          disabled={!recording || busy !== null}
          onClick={() =>
            void run('stop', async () => {
              await manager.stopVideo();
              return 'Stop requested. The glasses finish the file on their next loop pass.';
            })
          }
        >
          {busy === 'stop' ? 'Stopping…' : 'Stop video'}
        </button>
        <button type="button" className="btn btn-ghost" onClick={() => go('settings', 'oled')}>
          OLED test…
        </button>
      </div>
      {busy === 'capture' ? <p className="hint">The glasses take the photo and save it to microSD before answering (up to about 20 s).</p> : null}
      {why ? <p className="hint">{why}</p> : null}
      {message ? <Notice tone={message.tone}>{message.text}</Notice> : null}
      <p className="hint">Video: MJPEG in AVI, about 8 frames per second, 1–30 s. Photos and videos are saved on the glasses’ microSD card.</p>
    </Panel>
  );
}
