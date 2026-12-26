import { useEffect, useRef, useState } from 'react';
import { clearAiKey, saveAiKey, saveAiSettings, testAiProvider, type AiProviderStatus } from '../api/ai';
import { ApiError } from '../api/errors';
import { Field, Fields, Notice, Panel, type Tone } from '../components/ui';
import { useAnalysis } from '../state/analysis';

const KEY_HELP =
  'A Gemini API key from Google AI Studio. Google’s terms for the free (unpaid) tier allow it to use prompts and images to improve its products; check them before sending personal photos.';

function keyStatus(p: AiProviderStatus, storage: string): { tone: Tone; text: string } {
  if (p.keyError) return { tone: 'bad', text: p.keyError };
  if (!p.configured) return { tone: 'warn', text: 'Not configured' };
  if (p.keySource === 'env') return { tone: 'ok', text: 'Configured, from the .env file' };
  return { tone: 'ok', text: `Configured, stored in ${storage}` };
}

/**
 * Settings → AI provider: Google Gemini (the only provider), its model and
 * API key. A key typed here goes to this computer's server only; the page never
 * receives it back.
 */
export function AiProviderPanel() {
  const { ai, aiError, applyAi, refreshAi } = useAnalysis();
  const [key, setKey] = useState('');
  const [busy, setBusy] = useState<'select' | 'save' | 'clear' | 'test' | null>(null);
  const [message, setMessage] = useState<{ tone: Tone; text: string } | null>(null);
  const [confirmClear, setConfirmClear] = useState(false);
  const testAbort = useRef<AbortController | null>(null);
  useEffect(() => () => testAbort.current?.abort(), []);

  if (!ai) {
    return (
      <Panel title="AI provider" id="ai-provider">
        {aiError ? <Notice tone="bad">{aiError}</Notice> : <p className="hint">Loading…</p>}
      </Panel>
    );
  }

  const p = ai.providers[0];
  const status = keyStatus(p, ai.storage.location);

  const run = async (what: NonNullable<typeof busy>, work: () => Promise<void>) => {
    setBusy(what);
    setMessage(null);
    try {
      await work();
    } catch (err) {
      if (!(err instanceof DOMException && err.name === 'AbortError')) {
        setMessage({ tone: 'bad', text: err instanceof ApiError ? err.message : 'That did not work.' });
      }
    } finally {
      setBusy(null);
    }
  };

  const select = (model: string) =>
    run('select', async () => {
      applyAi(await saveAiSettings({ model }));
      setConfirmClear(false);
      setKey('');
    });

  const save = () =>
    run('save', async () => {
      const value = key.trim();
      applyAi(await saveAiKey(p.id, value));
      setKey('');
      setMessage({ tone: 'ok', text: `The ${p.label} key is saved. Use “Test connection” to check it.` });
    });

  const clear = () =>
    run('clear', async () => {
      applyAi(await clearAiKey(p.id));
      setConfirmClear(false);
      setMessage({ tone: 'ok', text: `The saved ${p.label} key was removed.` });
    });

  const test = () =>
    run('test', async () => {
      testAbort.current?.abort();
      const controller = new AbortController();
      testAbort.current = controller;
      const r = await testAiProvider(p.model, controller.signal);
      setMessage({ tone: 'ok', text: `Connected: ${p.label} accepted the key, and the model ${r.model} is available to it. (A model lookup only; nothing was generated or billed.)` });
    }).then(() => refreshAi()); // the gateway remembers the result, passed or failed (providers[].test)

  return (
    <Panel title="AI provider" id="ai-provider">
      {(ai.notices ?? []).map((n) => (
        <Notice key={n} tone="warn">
          {n}
        </Notice>
      ))}
      <p>
        Prompt Studio, the Media library and the glasses’ own requests (encoder long press) use <strong>{p.label}</strong> with the model below. When you
        analyze, the selected photos or video frames and the prompt are sent through this computer to <strong>{p.company}</strong>, an external service, and billed to the key’s
        account. Nothing is sent until you start an analysis.
      </p>
      <div className="grid-2">
        <div className="stack">
          <span className="label">Provider</span>
          <span>{p.label}</span>
          <label className="label" htmlFor="ai-model-select">
            Model
          </label>
          <select
            id="ai-model-select"
            className="input"
            value={p.model}
            disabled={busy !== null}
            onChange={(e) => void select(e.target.value)}
          >
            {p.models.map((m) => (
              <option key={m.id} value={m.id}>
                {m.label} ({m.id}) · {m.note}
              </option>
            ))}
          </select>
          <p className="hint">
            Models checked against {p.company}’s model list on {ai.catalogChecked}. All of them accept images.
          </p>
        </div>
        <Fields>
          <Field label="In use" tone={p.configured ? 'ok' : 'warn'}>
            {p.label} · <span className="mono">{p.model}</span>
          </Field>
          <Field label="API key" tone={status.tone}>
            {status.text}
          </Field>
          <Field label="Last test" tone={!p.test ? 'muted' : p.test.ok ? 'ok' : 'bad'}>
            {!p.test
              ? p.configured
                ? 'Not tested yet. A run tests it first automatically.'
                : 'Not tested (no key)'
              : p.test.ok
                ? `Passed for ${p.test.model}, ${new Date(p.test.at).toLocaleString()}`
                : `Failed for ${p.test.model}, ${new Date(p.test.at).toLocaleString()}: ${p.test.message ?? p.test.code ?? 'no details'}`}
          </Field>
          <Field label="Key storage">{ai.storage.location}</Field>
          <Field label="Request limits">
            {ai.limits.timeoutS} s per analysis · up to {ai.limits.maxImages} images · prompts up to 4000 characters
          </Field>
        </Fields>
      </div>

      <form
        className="stack"
        autoComplete="off"
        onSubmit={(e) => {
          e.preventDefault();
          if (key.trim()) void save();
        }}
      >
        <label className="label" htmlFor="ai-key">
          {p.configured && p.keySource !== 'env' ? `Replace the ${p.label} API key` : `${p.label} API key`}
        </label>
        <div className="row">
          <input
            id="ai-key"
            className="input mono"
            type="password"
            autoComplete="off"
            spellCheck={false}
            value={key}
            maxLength={512}
            placeholder={p.configured ? 'A key is saved (not shown). Paste a new one to replace it.' : 'Paste the API key'}
            onChange={(e) => setKey(e.target.value)}
          />
          <button type="submit" className="btn btn-primary" disabled={!key.trim() || busy !== null}>
            {busy === 'save' ? 'Saving…' : 'Save key'}
          </button>
        </div>
        <p className="hint">
          {KEY_HELP}{' '}
          <a href={p.keyPage} target="_blank" rel="noreferrer">
            Get a key
          </a>
          . The key goes to this computer’s server only, which keeps it in {ai.storage.location}. It is never stored in the browser and never shown
          again.
        </p>
      </form>

      <div className="row wrap">
        <button type="button" className="btn" disabled={!p.configured || busy !== null} onClick={() => void test()}>
          {busy === 'test' ? 'Testing…' : 'Test connection'}
        </button>
        {p.configured && p.keySource !== 'env' ? (
          confirmClear ? (
            <>
              <span>Remove the saved {p.label} key?</span>
              <button type="button" className="btn btn-danger" disabled={busy !== null} onClick={() => void clear()}>
                {busy === 'clear' ? 'Removing…' : 'Remove'}
              </button>
              <button type="button" className="btn btn-ghost" onClick={() => setConfirmClear(false)}>
                Keep it
              </button>
            </>
          ) : (
            <button type="button" className="btn btn-ghost" disabled={busy !== null} onClick={() => setConfirmClear(true)}>
              Remove key
            </button>
          )
        ) : null}
        <button type="button" className="btn btn-ghost" disabled={busy !== null} onClick={() => void refreshAi()}>
          Refresh
        </button>
      </div>
      {p.keySource === 'env' ? <p className="hint">This key comes from the .env file; remove it there and restart the server to clear it.</p> : null}
      {message ? <Notice tone={message.tone}>{message.text}</Notice> : null}
    </Panel>
  );
}
