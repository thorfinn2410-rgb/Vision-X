import { useEffect, useId, useState, type FormEvent } from 'react';
import type { ApiError } from '../api/errors';
import { requestPairCode, type BackgroundState } from '../api/gateway';
import { useConnection, useManager } from '../state/connection';
import { useGatewayStatus } from '../state/status';
import type { Availability, TransportKind } from '../transport/types';
import { BLETransport } from '../transport/BLETransport';
import { formatPairingCode } from '../lib/pairing';
import { Field, Fields, Notice, Panel, type Tone } from './ui';

/**
 * Settings → Pairing: the glasses' address (visionx.local by default), the
 * code shown on the glasses' OLED on request, "remember on this computer",
 * the wrong-glasses state and unpairing. Bluetooth stays available for the
 * basics without Wi-Fi.
 */
export function ConnectPanel({ background, onBackground }: { background?: BackgroundState | null; onBackground?: (enabled: boolean) => Promise<void> }) {
  const conn = useConnection();
  const manager = useManager();
  const gw = useGatewayStatus();
  const [address, setAddress] = useState(conn.suggestedAddress);
  const addressId = useId();
  const [ble, setBle] = useState<Availability | null>(null);

  useEffect(() => setAddress(conn.address ?? conn.suggestedAddress), [conn.address, conn.suggestedAddress]);
  useEffect(() => {
    void new BLETransport().availability().then(setBle);
  }, []);

  const busy = conn.phase === 'connecting' || conn.phase === 'verifying' || conn.phase === 'starting';
  const pairing = conn.phase === 'needsPairing' || conn.phase === 'verifying';
  const connected = conn.phase === 'connected';
  const wrong = gw.overview?.device.wrongDevice ?? null;
  const onConnect = (e: FormEvent) => {
    e.preventDefault();
    void manager.connect(address.trim() || 'visionx.local');
  };

  return (
    <Panel
      title="Pairing"
      id="pairing"
      actions={
        connected || pairing ? (
          <button type="button" className="btn btn-ghost" onClick={() => void manager.disconnect()}>
            {connected ? 'Unpair' : 'Cancel'}
          </button>
        ) : undefined
      }
    >
      {wrong ? (
        <Notice tone="bad">
          Wrong glasses: {gw.overview?.device.host ?? 'the address'} now answers as {wrong.found ?? 'an unknown device'}, but {wrong.expected} is paired. The
          pairing code is not sent to them. Switch on the paired glasses, or press Unpair and pair these glasses.
        </Notice>
      ) : null}

      {!connected && !pairing ? (
        <fieldset className="segmented" aria-label="Connection method">
          <legend>Connection method</legend>
          {(['wifi', 'ble'] as TransportKind[]).map((kind) => (
            <label key={kind} className={conn.transport === kind ? 'seg seg-on' : 'seg'}>
              <input
                type="radio"
                name="transport"
                value={kind}
                checked={conn.transport === kind}
                disabled={kind === 'ble' && ble?.available === false}
                onChange={() => void manager.selectTransport(kind)}
              />
              {kind === 'wifi' ? 'Wi-Fi' : 'Bluetooth'}
            </label>
          ))}
        </fieldset>
      ) : null}
      {!connected && !pairing && ble && !ble.available ? <p className="hint">Bluetooth unavailable: {ble.reason}</p> : null}

      {connected ? (
        <Paired background={background ?? null} onBackground={onBackground} />
      ) : pairing ? (
        <PairingForm />
      ) : conn.transport === 'ble' ? (
        <div className="stack">
          <p>
            Bluetooth reaches the glasses without a Wi-Fi network: status, live events, capture, OLED text and video start/stop. Photo and video files,
            OLED image pages, Wi-Fi settings and background operation need Wi-Fi.
          </p>
          <div className="row">
            <button type="button" className="btn btn-primary" disabled={busy} onClick={() => void manager.connect('')}>
              {conn.phase === 'connecting' ? 'Connecting…' : 'Choose glasses…'}
            </button>
          </div>
          <p className="hint">
            The browser lists nearby VisionX glasses. The first time, the system asks for a 6-digit Bluetooth code: the glasses show it on the OLED.
          </p>
        </div>
      ) : (
        <form className="stack" onSubmit={onConnect}>
          <label className="label" htmlFor={addressId}>
            Glasses address
          </label>
          <div className="row wrap">
            <input
              id={addressId}
              className="input mono"
              value={address}
              onChange={(e) => setAddress(e.target.value)}
              placeholder="visionx.local"
              autoComplete="off"
              spellCheck={false}
              inputMode="url"
            />
            <button type="submit" className="btn btn-primary" disabled={busy}>
              {conn.phase === 'connecting' ? 'Connecting…' : 'Connect'}
            </button>
          </div>
          <p className="hint">
            <span className="mono">visionx.local</span> finds the glasses on this Wi-Fi network; an IP address (shown on the OLED status line) works too. This
            computer must be on the same network.
          </p>
        </form>
      )}
      {conn.error && !pairing ? <Notice tone="bad">{conn.error.message}</Notice> : null}
    </Panel>
  );
}

function Paired({ background, onBackground }: { background: BackgroundState | null; onBackground?: (enabled: boolean) => Promise<void> }) {
  const conn = useConnection();
  const manager = useManager();
  const [busy, setBusy] = useState(false);
  const [pending, setPending] = useState<boolean | null>(null);
  const [message, setMessage] = useState<{ tone: Tone; text: string } | null>(null);
  const onWifi = conn.transport === 'wifi';
  const remembered = background?.background.enabled ?? null;

  const toggle = async (on: boolean) => {
    manager.setRememberPairing(on);
    if (!onBackground) return;
    setBusy(true);
    setPending(on);
    setMessage(null);
    try {
      await onBackground(on);
      setMessage({
        tone: 'ok',
        text: on
          ? 'This computer remembers the pairing: reloads and restarts reconnect without the code, and the glasses’ AI requests are answered with this website closed.'
          : 'This computer forgot the pairing code. This tab stays paired until you unpair.',
      });
    } catch (err) {
      setMessage({ tone: 'bad', text: (err as ApiError).message });
    } finally {
      setBusy(false);
      setPending(null);
    }
  };

  return (
    <div className="stack">
      <Fields>
        <Field label="Paired with" tone="ok">
          {conn.info?.name ?? 'VisionX'} at <span className="mono">{conn.address ?? 'Bluetooth'}</span>
          <span className="sub"> · {onWifi ? 'Wi-Fi' : 'Bluetooth'}</span>
        </Field>
        {onWifi ? (
          <Field label="Remembered on this computer" tone={remembered ? 'ok' : remembered === false ? 'muted' : undefined}>
            {remembered === null ? 'Checking…' : remembered ? `Yes, for ${background?.background.device}` : 'No'}
          </Field>
        ) : null}
      </Fields>
      {onWifi ? (
        <>
          <label className="check">
            <input type="checkbox" checked={pending ?? remembered ?? false} disabled={busy || remembered === null} onChange={(e) => void toggle(e.target.checked)} />
            Remember on this computer
          </label>
          <p className="hint">
            The gateway then keeps the code in its state folder (readable only by your user): this page reconnects after a reload or a restart, and the
            gateway answers the glasses’ AI requests while no page is open (not while the computer sleeps). Unpair forgets it.
          </p>
        </>
      ) : (
        <p className="hint">
          Bluetooth also pairs at the system level (the 6-digit passkey on the OLED). To remove that pairing, forget “VisionX” in this computer’s Bluetooth
          settings.
        </p>
      )}
      {message ? <Notice tone={message.tone}>{message.text}</Notice> : null}
    </div>
  );
}

/** The code is shown on the glasses' OLED on request; it never travels over the network. */
function PairingForm() {
  const conn = useConnection();
  const manager = useManager();
  const [code, setCode] = useState('');
  const codeId = useId();
  const helpId = useId();
  const [remember, setRemember] = useState(() => manager.rememberPairing());
  const [now, setNow] = useState(() => Date.now());
  const [asking, setAsking] = useState(false);
  const [shown, setShown] = useState<{ tone: Tone; text: string; until?: number } | null>(null);
  const [retryAt, setRetryAt] = useState<number | null>(null);

  const locked = conn.lockedUntil !== null && conn.lockedUntil > now;
  const waiting = retryAt !== null && retryAt > now;
  const ticking = locked || waiting || (shown?.until !== undefined && shown.until > now);
  useEffect(() => {
    if (!ticking) return;
    const timer = setInterval(() => setNow(Date.now()), 1000);
    return () => clearInterval(timer);
  }, [ticking]);

  const ask = async () => {
    setAsking(true);
    setShown(null);
    try {
      const r = await requestPairCode();
      const t = Date.now();
      setNow(t);
      if (r.ok) {
        setShown({ tone: 'ok', text: 'The glasses show the pairing code on the OLED now. Type it below.', until: t + r.shownForMs });
        setRetryAt(null);
      } else if (r.status === 429) {
        const s = r.retryAfterS ?? 15;
        setRetryAt(t + s * 1000);
        setShown({ tone: 'warn', text: 'The code was shown moments ago: look at the glasses.' });
      } else if (r.status === 409) {
        setShown({ tone: 'warn', text: 'The glasses are recording a video. Stop the recording (hold the touch sensor 3 s), then ask again.' });
      } else if (r.status === 503) {
        setShown({ tone: 'bad', text: 'The glasses have no pairing code yet. Restart them: the code is created when their web server starts.' });
      } else if (r.status === 501) {
        setShown({ tone: 'warn', text: `${r.message}` });
      } else {
        setShown({ tone: 'bad', text: r.message });
      }
    } catch (err) {
      setShown({ tone: 'bad', text: (err as ApiError).message });
    } finally {
      setAsking(false);
    }
  };

  const onSubmit = async (e: FormEvent) => {
    e.preventDefault();
    const ok = await manager.pair(code);
    if (ok) setCode('');
  };

  const left = shown?.until ? Math.max(0, Math.ceil((shown.until - now) / 1000)) : 0;
  return (
    <form className="stack" onSubmit={onSubmit}>
      <p>
        Found <strong>{conn.info?.name ?? 'VisionX'}</strong> at <span className="mono">{conn.address}</span>
        {conn.info ? <> (firmware {conn.info.firmware})</> : null}.
      </p>
      {conn.transport === 'wifi' ? (
        <div className="row wrap">
          <button type="button" className="btn" disabled={asking || waiting} onClick={() => void ask()}>
            {asking ? 'Asking the glasses…' : waiting ? `Show code on glasses (in ${Math.ceil(((retryAt ?? now) - now) / 1000)} s)` : 'Show code on glasses'}
          </button>
          {shown ? (
            <Notice tone={shown.tone}>
              {shown.text}
              {left > 0 ? ` (${left} s left)` : ''}
            </Notice>
          ) : null}
        </div>
      ) : null}
      <label className="label" htmlFor={codeId}>
        Pairing code
      </label>
      <p className="hint" id={helpId}>
        {conn.transport === 'wifi'
          ? 'Press “Show code on glasses”: the glasses show their code on the OLED for 60 s. The code is never sent over the network to this page.'
          : 'The code the glasses show on their OLED (or auth show on the USB console).'}{' '}
        It is kept in this browser tab only.
      </p>
      <div className="row wrap">
        <input
          id={codeId}
          className="input mono code-input"
          value={code}
          onChange={(e) => setCode(formatPairingCode(e.target.value))}
          placeholder="XXXX-XXXX-XXXX-XXXX-XXXX-XXXX"
          autoComplete="off"
          autoCapitalize="characters"
          spellCheck={false}
          aria-describedby={helpId}
          disabled={locked}
        />
        <button type="submit" className="btn btn-primary" disabled={locked || conn.phase === 'verifying' || !code}>
          {conn.phase === 'verifying' ? 'Checking…' : 'Pair'}
        </button>
      </div>
      {conn.transport === 'wifi' ? (
        <label className="check">
          <input
            type="checkbox"
            checked={remember}
            onChange={(e) => {
              setRemember(e.target.checked);
              manager.setRememberPairing(e.target.checked);
            }}
          />
          Remember on this computer
        </label>
      ) : null}
      {locked ? (
        <Notice tone="bad">Too many wrong codes. The glasses accept codes again in {Math.ceil(((conn.lockedUntil ?? now) - now) / 1000)} s.</Notice>
      ) : conn.error ? (
        <Notice tone="bad">{conn.error.message}</Notice>
      ) : null}
    </form>
  );
}
