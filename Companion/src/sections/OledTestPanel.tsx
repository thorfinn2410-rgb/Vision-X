import { useMemo, useState } from 'react';
import type { ApiError } from '../api/errors';
import { LIMITS, textScreens } from '../api/types';
import { BitmapPreview, TextScreens } from '../components/OledPreview';
import { Field, Fields, Notice, Panel, type Tone } from '../components/ui';
import { formatHex, utf8Length } from '../lib/format';
import { renderTextPages, type RenderedPages } from '../oled/bitmap';
import { layoutDeviceText } from '../oled/deviceText';
import { chooseMode, type OledMode } from '../oled/send';
import { useConnection, useDeviceEvents, useManager } from '../state/connection';

const DURATIONS: Array<{ ms: number; label: string }> = [
  { ms: 5_000, label: '5 seconds' },
  { ms: 10_000, label: '10 seconds' },
  { ms: 30_000, label: '30 seconds' },
  { ms: 60_000, label: '1 minute' },
  { ms: 300_000, label: '5 minutes' },
  { ms: LIMITS.displayDurationMaxMs, label: '10 minutes' },
  { ms: 0, label: 'Until replaced or cleared' },
];

interface LastUpdate {
  text: string;
  /** Screens on the OLED (the event's paged pages, at least 1 for text). */
  screens: number;
  cleared: boolean;
  source: string;
  at: number;
}

/** Settings → OLED test: send text or image pages to the glasses' display, with a preview of the firmware's layout. */
export function OledTestPanel() {
  const conn = useConnection();
  const manager = useManager();
  const [text, setText] = useState('');
  const [mode, setMode] = useState<OledMode>('auto');
  const [duration, setDuration] = useState(30_000);
  const [busy, setBusy] = useState(false);
  const [message, setMessage] = useState<{ tone: Tone; text: string } | null>(null);
  const [last, setLast] = useState<LastUpdate | null>(null);

  useDeviceEvents((event) => {
    if (event.event === 'DISPLAY_UPDATE') {
      setLast({
        text: typeof event.text === 'string' ? event.text : '',
        screens: textScreens({ pages: event.pages, cleared: event.cleared }),
        cleared: event.cleared === true,
        source: typeof event.source === 'string' ? event.source : 'device',
        at: Date.now(),
      });
    }
  });

  const overBle = conn.transport === 'ble';
  // Image pages are 1–8 KB: Wi-Fi only. Over Bluetooth, text goes in the device font.
  const effective = overBle ? 'text' : chooseMode(text, mode);
  const bytes = utf8Length(text);
  const layout = useMemo(() => layoutDeviceText(text), [text]);
  const rendered = useMemo<RenderedPages | null>(() => {
    if (effective !== 'image' || !text.trim()) return null;
    try {
      return renderTextPages(text);
    } catch {
      return null;
    }
  }, [text, effective]);

  const display = conn.status?.display;
  const connected = conn.phase === 'connected';
  const tooLong = effective === 'text' && bytes > LIMITS.displayTextBytes;

  const send = async () => {
    setBusy(true);
    setMessage(null);
    try {
      if (effective === 'text') {
        const r = await manager.showText(text, duration);
        const screens = textScreens(r);
        setMessage({ tone: 'ok', text: `The glasses accepted the text: ${screens} screen${screens === 1 ? '' : 's'}${r.truncatedOnDisplay ? ', shortened to fit' : ''}.` });
      } else if (rendered) {
        const r = await manager.showBitmap(rendered.bytes, rendered.pageCount, duration);
        setMessage({ tone: 'ok', text: `The glasses accepted ${r.pages} image page${r.pages === 1 ? '' : 's'}.` });
      }
    } catch (err) {
      setMessage({ tone: 'bad', text: (err as ApiError).message });
    } finally {
      setBusy(false);
      void manager.refreshStatus();
    }
  };

  const clear = async () => {
    setBusy(true);
    setMessage(null);
    try {
      await manager.clearDisplay();
      setMessage({ tone: 'ok', text: 'The glasses accepted the request and cleared the text.' });
    } catch (err) {
      setMessage({ tone: 'bad', text: (err as ApiError).message });
    } finally {
      setBusy(false);
    }
  };

  return (
    <Panel title="OLED test" id="oled">
      {!connected ? <p className="hint">Unavailable: connect to the glasses to use the display.</p> : null}
      {display ? (
        <Fields>
          <Field label="Panel" tone={display.panelFound ? 'ok' : 'bad'}>
            {display.panelFound ? `Found at I2C address ${formatHex(display.address)}` : 'No panel answered on I2C'}
          </Field>
          <Field label="Controller" tone="muted">
            Not reported by the firmware API
          </Field>
          <Field label="Resolution">
            {display.width ?? 128} × {display.height ?? 64} pixels
          </Field>
          <Field label="Rendering" tone={display.state === 'Ready' ? 'ok' : 'bad'}>
            {display.state}
            {display.lastError !== 'None' ? <span className="sub"> · last error {display.lastError}</span> : null}
          </Field>
          <Field label="Frames drawn">{display.framesPresented}</Field>
          <Field label="Render failures" tone={display.renderFailures ? 'warn' : undefined}>
            {display.renderFailures}
          </Field>
          <Field label="Showing">
            {display.answer ? `AI answer ${display.answer.id}, page ${display.answer.page + 1} of ${display.answer.pages}` : display.imageShown ? 'Image pages from this website' : display.textPaged ? 'Paged text' : 'Text or status screen'}
          </Field>
          {display.recoveryAttempts !== undefined ? (
            <Field label="Recovery" tone={display.initFailures ? 'warn' : undefined}>
              {display.initFailures ?? 0} init failures · {display.recoveries ?? 0} of {display.recoveryAttempts} recoveries
              {display.retryDelayMs ? <span className="sub"> · next try in {Math.round(display.retryDelayMs / 1000)} s</span> : null}
            </Field>
          ) : null}
        </Fields>
      ) : null}
      {last ? (
        <p className="hint">
          Last display change reported by the glasses ({last.source}):{' '}
          {last.cleared ? 'cleared' : `“${last.text}${last.text.length >= 47 ? '…' : ''}”, ${last.screens} screen${last.screens === 1 ? '' : 's'}`}.
        </p>
      ) : null}
      <p className="hint">The firmware reports the display’s state, not its contents: this website cannot read back what the OLED shows.</p>

      <label className="label" htmlFor="oled-text">
        Text
      </label>
      <textarea
        id="oled-text"
        className="input textarea"
        rows={4}
        value={text}
        onChange={(e) => setText(e.target.value)}
        placeholder="The door is on your left."
        aria-describedby="oled-count"
      />
      <p id="oled-count" className={`hint ${tooLong ? 'tone-bad' : ''}`}>
        {bytes}/{LIMITS.displayTextBytes} bytes
        {effective === 'text' && layout.unsupported ? ` · ${layout.unsupported} character${layout.unsupported === 1 ? '' : 's'} will show as “?”` : ''}
      </p>

      <div className="row wrap">
        <fieldset className="segmented">
          <legend>Send as</legend>
          {(
            [
              ['auto', 'Automatic'],
              ['text', 'Device font'],
              ['image', 'Image'],
            ] as Array<[OledMode, string]>
          ).map(([value, label]) => (
            <label key={value} className={mode === value ? 'seg seg-on' : 'seg'}>
              <input
                type="radio"
                name="oled-mode"
                value={value}
                checked={mode === value}
                disabled={overBle && value === 'image'}
                onChange={() => setMode(value)}
              />
              {label}
            </label>
          ))}
        </fieldset>
        <label className="inline-label">
          Show for
          <select className="input" value={duration} onChange={(e) => setDuration(Number(e.target.value))}>
            {DURATIONS.map((d) => (
              <option key={d.ms} value={d.ms}>
                {d.label}
              </option>
            ))}
          </select>
        </label>
      </div>
      <p className="hint">
        {effective === 'text'
          ? 'Device font: English and accented Latin letters (5×7 font, 21 characters × 4 lines).'
          : 'Image: drawn with this computer’s fonts, so Hindi, Telugu and other scripts keep their shapes. Up to 8 pages of 128×64 pixels.'}{' '}
        Long text is split into pages that turn every 4 s; the encoder scrolls them.
      </p>
      {overBle ? (
        <p className="hint">
          Connected over Bluetooth: text only. Image pages (for Hindi, Telugu and other scripts) need Wi-Fi
          {layout.unsupported ? `; ${layout.unsupported} character${layout.unsupported === 1 ? '' : 's'} of this text will show as “?”` : ''}.
        </p>
      ) : null}

      <h3 className="h3">Preview</h3>
      {text.trim() === '' ? (
        <p className="hint">Type some text to see how the glasses will show it.</p>
      ) : effective === 'text' ? (
        <>
          <TextScreens screens={layout.screens} />
          <p className="hint">
            Line breaks and pages as the firmware lays them out
            {layout.truncated ? '; text beyond 8 pages is cut' : ''}. The glasses draw it in their own 5×7 font.
          </p>
        </>
      ) : rendered ? (
        <>
          <BitmapPreview bytes={rendered.bytes} pageCount={rendered.pageCount} />
          <p className="hint">
            These are the exact pixels that will be sent{rendered.truncated ? '. Text beyond 8 pages is cut' : ''}. Checked on screen only, not yet on
            the real panel.
          </p>
        </>
      ) : (
        <Notice tone="bad">This browser could not draw the image.</Notice>
      )}

      <div className="row wrap">
        <button type="button" className="btn btn-primary" disabled={!connected || busy || !text.trim() || tooLong || (effective === 'image' && !rendered)} onClick={() => void send()}>
          {busy ? 'Sending…' : 'Send to OLED'}
        </button>
        <button type="button" className="btn" disabled={!connected || busy} onClick={() => void clear()}>
          Clear display
        </button>
      </div>
      {message ? <Notice tone={message.tone}>{message.text}</Notice> : null}
    </Panel>
  );
}
