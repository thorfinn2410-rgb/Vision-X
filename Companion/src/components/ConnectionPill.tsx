import type { ConnectionState } from '../transport/ConnectionManager';
import { Dot, type Tone } from './ui';

/** The connection indicator: derived from the manager's real state only. */
export function describeConnection(s: ConnectionState): { tone: Tone; text: string; detail: string | null } {
  switch (s.phase) {
    case 'starting':
      return { tone: 'muted', text: 'Starting…', detail: null };
    case 'idle':
      return { tone: 'muted', text: 'Not connected', detail: null };
    case 'connecting':
      return { tone: 'info', text: 'Connecting…', detail: s.address };
    case 'needsPairing':
      return { tone: 'warn', text: 'Pairing needed', detail: s.address };
    case 'verifying':
      return { tone: 'info', text: 'Checking code…', detail: s.address };
    case 'connected': {
      if (s.statusError) return { tone: 'bad', text: 'Glasses not answering', detail: s.statusError.message };
      if (s.live === 'live') return { tone: 'ok', text: 'Connected', detail: 'Live events on' };
      if (s.live === 'retrying') {
        const secs = s.liveRetryInMs ? Math.ceil(s.liveRetryInMs / 1000) : null;
        return { tone: 'warn', text: 'Connected', detail: `Live events reconnecting${secs ? ` in ${secs} s` : ''}` };
      }
      return { tone: 'info', text: 'Connected', detail: 'Opening live events…' };
    }
  }
}

export function ConnectionPill({ state }: { state: ConnectionState }) {
  const d = describeConnection(state);
  return (
    <div className={`pill pill-${d.tone}`} role="status" aria-live="polite" title={d.detail ?? undefined}>
      <Dot tone={d.tone} />
      <span className="pill-text">{d.text}</span>
      {d.detail ? <span className="pill-detail">{d.detail}</span> : null}
    </div>
  );
}
