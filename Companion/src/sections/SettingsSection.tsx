import { useCallback, useEffect, useState } from 'react';
import { saveAiSettings, type AiMediaDefaults, type AiTimeouts } from '../api/ai';
import { ApiError } from '../api/errors';
import type { BackgroundSettingsChange, BackgroundState } from '../api/gateway';
import { ConnectPanel } from '../components/ConnectPanel';
import { Field, Fields, Notice, Panel, type Tone } from '../components/ui';
import { ago, formatDuration } from '../lib/format';
import { usePoll } from '../lib/usePoll';
import { useAnalysis } from '../state/analysis';
import { useConnection, useManager } from '../state/connection';
import { useSectionActive } from '../state/navigation';
import { AccessPanel } from './AccessPanel';
import { AiProviderPanel } from './AiProviderPanel';
import { DiagnosticsPanels } from './DiagnosticsPanels';
import { OledTestPanel } from './OledTestPanel';
import { WifiPanel } from './WifiPanel';

const JUMPS: Array<[string, string]> = [
  ['pairing', 'Pairing'],
  ['wifi', 'Glasses Wi-Fi'],
  ['access', 'Phone access'],
  ['ai-provider', 'Google Gemini'],
  ['ai-defaults', 'AI defaults'],
  ['answers', 'Answers on the glasses'],
  ['oled', 'OLED test'],
  ['diagnostics', 'Diagnostics'],
];

/**
 * Connection & AI Settings: pairing, the glasses' Wi-Fi, phone access,
 * Google Gemini (model, key, test, timeouts), the global media default,
 * automatic answers, the OLED test and the glasses' diagnostics. Only
 * settings the firmware or this computer's gateway really have.
 */
export function SettingsSection() {
  const conn = useConnection();
  const bg = useBackground();
  const connected = conn.phase === 'connected';
  return (
    <div className="section-stack">
      <nav className="jump-nav" aria-label="Settings on this page">
        {JUMPS.map(([id, label]) => (
          <button key={id} type="button" className="btn btn-small btn-ghost" onClick={() => document.getElementById(`${id}-title`)?.scrollIntoView?.({ block: 'start' })}>
            {label}
          </button>
        ))}
      </nav>
      <ConnectPanel background={bg.state} onBackground={bg.setEnabled} />
      {connected && conn.transport === 'wifi' ? (
        <WifiPanel />
      ) : (
        <Panel title="Glasses Wi-Fi" id="wifi">
          <p className="hint">
            Unavailable: {connected ? 'Bluetooth does not carry the network functions; connect over Wi-Fi.' : 'the glasses’ Wi-Fi settings are read from the glasses. Pair over Wi-Fi first.'}
          </p>
        </Panel>
      )}
      <AccessPanel />
      <AiProviderPanel />
      <AiDefaultsPanel />
      <AnswersPanel bg={bg} />
      <OledTestPanel />
      <DiagnosticsPanels />
      <Panel title="Not adjustable from the website" id="fixed-settings">
        <p className="hint">
          The firmware has no API for camera image settings, OLED brightness, Bluetooth on/off or the battery (not measured yet). These stay as built
          into the firmware, so the website shows no controls for them.
        </p>
      </Panel>
    </div>
  );
}

interface Background {
  state: BackgroundState | null;
  error: ApiError | null;
  setEnabled(enabled: boolean): Promise<void>;
  save(change: BackgroundSettingsChange): Promise<void>;
}

/** The gateway's background state (GET /gateway/background, with the pairing code): read every 5 s while Settings is shown. */
function useBackground(): Background {
  const conn = useConnection();
  const manager = useManager();
  const active = useSectionActive();
  const onWifi = conn.phase === 'connected' && conn.transport === 'wifi';
  const [state, setState] = useState<BackgroundState | null>(null);
  const [error, setError] = useState<ApiError | null>(null);
  const refresh = useCallback(async () => {
    try {
      setState(await manager.backgroundState());
      setError(null);
    } catch (err) {
      setError(err as ApiError);
    }
  }, [manager]);
  useEffect(() => {
    if (!onWifi) setState(null);
  }, [onWifi]);
  usePoll(refresh, 5_000, active && onWifi);
  const setEnabled = useCallback(
    async (enabled: boolean) => {
      setState(await manager.setBackground(enabled));
      setError(null);
    },
    [manager],
  );
  const save = useCallback(
    async (change: BackgroundSettingsChange) => {
      setState(await manager.saveBackgroundSettings(change));
      setError(null);
    },
    [manager],
  );
  return { state, error, setEnabled, save };
}

/** The global media default (a prompt's "Default") and the timeouts. This computer only. */
function AiDefaultsPanel() {
  const { ai, applyAi } = useAnalysis();
  const [media, setMedia] = useState<AiMediaDefaults | null>(null);
  const [timeouts, setTimeouts] = useState<AiTimeouts | null>(null);
  const [busy, setBusy] = useState(false);
  const [message, setMessage] = useState<{ tone: Tone; text: string } | null>(null);
  useEffect(() => {
    if (ai) {
      setMedia(ai.media);
      setTimeouts(ai.timeouts);
    }
  }, [ai]);

  if (!ai || !media || !timeouts) {
    return (
      <Panel title="AI defaults" id="ai-defaults">
        <p className="hint">Loading…</p>
      </Panel>
    );
  }
  const l = ai.limits;
  const dirty =
    media.photos !== ai.media.photos || media.video !== ai.media.video || media.frames !== ai.media.frames || timeouts.analysisS !== ai.timeouts.analysisS || timeouts.mediaWaitS !== ai.timeouts.mediaWaitS;
  const noMedia = media.photos === 0 && !media.video;
  const range = (min: number, max: number) => Array.from({ length: max - min + 1 }, (_, i) => min + i);

  const save = async () => {
    setBusy(true);
    setMessage(null);
    try {
      applyAi(await saveAiSettings({ media, timeouts }));
      setMessage({ tone: 'ok', text: 'Saved. Prompts set to “Default” use these media from now on.' });
    } catch (err) {
      setMessage({ tone: 'bad', text: err instanceof ApiError ? err.message : 'The defaults could not be saved.' });
    } finally {
      setBusy(false);
    }
  };

  return (
    <Panel title="AI defaults" id="ai-defaults">
      <form
        className="stack"
        onSubmit={(e) => {
          e.preventDefault();
          if (dirty && !noMedia) void save();
        }}
      >
        <fieldset className="fieldset">
          <legend>Default media selection</legend>
          <div className="row wrap">
            <label className="inline-label">
              Latest photos
              <select className="input input-narrow" value={media.photos} onChange={(e) => setMedia({ ...media, photos: Number(e.target.value) })}>
                {range(0, l.maxPhotos).map((n) => (
                  <option key={n} value={n}>
                    {n}
                  </option>
                ))}
              </select>
            </label>
            <label className="inline-label">
              Latest video
              <select className="input input-narrow" value={media.video ? 'yes' : 'no'} onChange={(e) => setMedia({ ...media, video: e.target.value === 'yes' })}>
                <option value="yes">Yes</option>
                <option value="no">No</option>
              </select>
            </label>
            <label className="inline-label">
              Video frames
              <select className="input input-narrow" value={media.frames} disabled={!media.video} onChange={(e) => setMedia({ ...media, frames: Number(e.target.value) })}>
                {range(1, l.maxFrames).map((n) => (
                  <option key={n} value={n}>
                    {n}
                  </option>
                ))}
              </select>
            </label>
          </div>
          <p className="hint">
            What a prompt sends when its media are set to “Default” in Prompt Studio, and what the glasses’ long press sends with such a prompt. A manual
            selection in the Media Library replaces it once.
          </p>
          {noMedia ? <Notice tone="warn">Include at least one photo or the latest video.</Notice> : null}
        </fieldset>
        <fieldset className="fieldset">
          <legend>Timeouts</legend>
          <div className="row wrap">
            <label className="inline-label">
              Analysis (s)
              <input
                className="input input-narrow"
                type="number"
                min={l.analysisTimeoutS[0]}
                max={l.analysisTimeoutS[1]}
                value={timeouts.analysisS}
                onChange={(e) => setTimeouts({ ...timeouts, analysisS: Number(e.target.value) })}
              />
            </label>
            <label className="inline-label">
              Waiting for media (s)
              <input
                className="input input-narrow"
                type="number"
                min={l.mediaWaitS[0]}
                max={l.mediaWaitS[1]}
                value={timeouts.mediaWaitS}
                onChange={(e) => setTimeouts({ ...timeouts, mediaWaitS: Number(e.target.value) })}
              />
            </label>
          </div>
          <p className="hint">
            Analysis: how long one Gemini request may take ({l.analysisTimeoutS[0]}–{l.analysisTimeoutS[1]} s). Waiting for media: how long a job waits for
            a new photo or video to arrive from the glasses ({l.mediaWaitS[0]}–{l.mediaWaitS[1]} s).
          </p>
        </fieldset>
        <div className="row wrap">
          <button type="submit" className="btn btn-primary" disabled={!dirty || noMedia || busy}>
            {busy ? 'Saving…' : 'Save defaults'}
          </button>
          {dirty ? (
            <button
              type="button"
              className="btn btn-ghost"
              onClick={() => {
                setMedia(ai.media);
                setTimeouts(ai.timeouts);
              }}
            >
              Undo changes
            </button>
          ) : null}
        </div>
        {message ? <Notice tone={message.tone}>{message.text}</Notice> : null}
      </form>
    </Panel>
  );
}

const EVENT_STATES: Record<string, { tone: Tone; text: string }> = {
  live: { tone: 'ok', text: 'Connected, receiving events' },
  connecting: { tone: 'info', text: 'Connecting…' },
  authenticating: { tone: 'info', text: 'Authenticating…' },
  retrying: { tone: 'warn', text: 'Reconnecting…' },
  idle: { tone: 'muted', text: 'Not connected' },
  authFailed: { tone: 'bad', text: 'Pairing code refused' },
};

/** Automatic answers to the glasses' long press (POST /gateway/background/settings {autoAnswer}). Needs the pairing code. */
function AnswersPanel({ bg }: { bg: Background }) {
  const conn = useConnection();
  const [busy, setBusy] = useState(false);
  const [message, setMessage] = useState<{ tone: Tone; text: string } | null>(null);
  const onWifi = conn.phase === 'connected' && conn.transport === 'wifi';
  const s = bg.state;

  if (!onWifi) {
    return (
      <Panel title="Answers on the glasses" id="answers">
        <p className="hint">Unavailable: pair over Wi-Fi first. The gateway answers the glasses’ requests over its own Wi-Fi connection to them.</p>
      </Panel>
    );
  }

  const toggle = async (autoAnswer: boolean) => {
    setBusy(true);
    setMessage(null);
    try {
      await bg.save({ autoAnswer });
      setMessage({ tone: 'ok', text: autoAnswer ? 'A long press on the glasses now gets an AI answer on the OLED.' : 'A long press now gets a short note on the OLED; nothing is sent to Gemini.' });
    } catch (err) {
      setMessage({ tone: 'bad', text: (err as ApiError).message });
    } finally {
      setBusy(false);
    }
  };

  const ev = s ? (EVENT_STATES[s.events.state] ?? { tone: 'muted' as Tone, text: s.events.state }) : null;
  return (
    <Panel title="Answers on the glasses" id="answers">
      {bg.error && !s ? <Notice tone="bad">The gateway status is not available: {bg.error.message}</Notice> : null}
      <label className="check">
        <input type="checkbox" checked={s?.settings.autoAnswer ?? false} disabled={busy || !s} onChange={(e) => void toggle(e.target.checked)} />
        Answer the glasses’ AI requests automatically
      </label>
      <p className="hint">
        On: a long press of the encoder sends the active Prompt Studio prompt{s ? ` (“${s.settings.activePromptName}”)` : ''} with its media to Google Gemini,
        and the answer is shown on the OLED, summary first. Off: nothing is sent.
      </p>
      {s && ev ? (
        <Fields>
          <Field label="Gateway connection to the glasses" tone={ev.tone}>
            {ev.text}
            <span className="sub">
              {' '}
              · last event {ago(s.serverTime, s.events.lastEventAt)}
              {s.events.reconnects ? ` · ${s.events.reconnects} reconnect${s.events.reconnects === 1 ? '' : 's'}` : ''}
            </span>
          </Field>
          <Field label="Background mode" tone={s.background.enabled ? 'ok' : 'muted'}>
            {s.background.enabled ? `On for ${s.background.device} (works with this website closed)` : 'Off: only while a website tab is connected'}
          </Field>
          <Field label="Gateway">
            Up {formatDuration(s.gateway.uptimeMs)}
            <span className="sub"> · {s.gateway.access === 'lan' ? 'open to this network' : 'this computer only'}</span>
          </Field>
        </Fields>
      ) : null}
      {s?.events.lastError ? <Notice tone="warn">{s.events.lastError}</Notice> : null}
      {message ? <Notice tone={message.tone}>{message.text}</Notice> : null}
    </Panel>
  );
}
