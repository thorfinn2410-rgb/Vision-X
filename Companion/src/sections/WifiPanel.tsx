import { useCallback, useEffect, useState } from 'react';
import type { ApiError } from '../api/errors';
import type { NetworkDetails, NetworkMode } from '../api/types';
import { Dialog, Field, Fields, Notice, Panel, type Tone } from '../components/ui';
import { formatDuration } from '../lib/format';
import { useConnection, useDeviceEvents, useManager } from '../state/connection';

const MODE_LABELS: Record<NetworkMode, string> = {
  automatic: 'Automatic (best saved network)',
  phonePriority: 'Phone hotspot first',
  manual: 'Manual (one network)',
};

function signalTone(rssi: number | null | undefined): Tone {
  if (rssi === null || rssi === undefined) return 'muted';
  if (rssi >= -67) return 'ok';
  if (rssi >= -78) return 'warn';
  return 'bad';
}

export function WifiPanel() {
  const manager = useManager();
  const conn = useConnection();
  const [net, setNet] = useState<NetworkDetails | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [message, setMessage] = useState<{ tone: Tone; text: string } | null>(null);
  const [setupOpen, setSetupOpen] = useState(false);

  const load = useCallback(async () => {
    try {
      setNet(await manager.network());
      setError(null);
    } catch (err) {
      setError((err as ApiError).message);
    }
  }, [manager]);

  useEffect(() => {
    void load();
  }, [load, conn.syncGeneration]);

  useDeviceEvents((event) => {
    if (event.event === 'WIFI_CONNECTED' || event.event === 'WIFI_DISCONNECTED') void load();
  });

  const act = async (label: string, action: () => Promise<unknown>, after?: () => void) => {
    setMessage(null);
    try {
      await action();
      setMessage({ tone: 'ok', text: label });
      after?.();
    } catch (err) {
      setMessage({ tone: 'bad', text: (err as ApiError).message });
    }
  };

  // Live parts come from /api/status (polled); the lists from /api/network.
  const live = conn.status?.network;
  const wifi = live?.wifi ?? net?.wifi;
  const internet = live?.internet ?? net?.internet;
  const gateway = live?.gateway ?? net?.gateway;
  const mode = live?.selection.mode ?? net?.mode ?? 'automatic';

  return (
    <Panel
      title="Glasses Wi-Fi"
      id="wifi"
      actions={
        <button type="button" className="btn" onClick={() => void load()}>
          Reload networks
        </button>
      }
    >
      {error ? <Notice tone="bad">{error}</Notice> : null}
      <Fields>
        <Field label="Status" tone={wifi?.connected ? 'ok' : 'bad'}>
          {wifi ? (wifi.connected ? `Connected to ${wifi.ssid}` : wifi.state) : 'unknown'}
        </Field>
        <Field label="Signal" tone={signalTone(wifi?.rssiDbm)}>
          {wifi?.rssiDbm !== null && wifi?.rssiDbm !== undefined ? `${wifi.rssiDbm} dBm, channel ${wifi.channel ?? '?'}` : 'unknown'}
        </Field>
        <Field label="Connected for">{formatDuration(wifi?.connectedForMs)}</Field>
        <Field label="Reconnects">{wifi?.reconnectCount ?? 'unknown'}</Field>
        <Field label="Router (gateway)">
          {gateway?.known ? `${gateway.latencyMs} ms round trip, ${gateway.lossPercent}% loss` : 'not measured yet'}
        </Field>
        <Field label="Internet" tone={internet?.state === 'Reachable' ? 'ok' : internet?.state === 'Unreachable' ? 'bad' : 'muted'}>
          {internet?.state === 'Unknown' ? 'Not tested' : internet?.state ?? 'unknown'}
          {internet?.ageMs !== null && internet?.ageMs !== undefined ? <span className="sub"> · {formatDuration(internet.ageMs)} ago</span> : null}
        </Field>
      </Fields>
      <p className="hint">
        The internet test pings 8.8.8.8 from the glasses; networks that block ping report “Unreachable”. It does not measure speed.
      </p>

      <div className="row wrap">
        <button type="button" className="btn" onClick={() => void act('Internet test started. The result appears above in a few seconds.', () => manager.internetCheck())}>
          Test internet
        </button>
        <button
          type="button"
          className="btn"
          onClick={() => void act('Scan requested. Results appear below in a few seconds.', () => manager.scanNetworks(), () => setTimeout(() => void load(), 5000))}
        >
          Scan for networks
        </button>
        <label className="inline-label">
          Network choice
          <select
            className="input"
            value={mode}
            onChange={(e) => {
              const next = e.target.value as NetworkMode;
              if (next === 'manual') {
                const slot = net?.saved.find((s) => s.current)?.slot ?? net?.saved[0]?.slot;
                if (slot === undefined) {
                  setMessage({ tone: 'bad', text: 'Manual mode needs a saved network.' });
                  return;
                }
                void act(`Manual mode: only ${net?.saved.find((s) => s.slot === slot)?.ssid}.`, () => manager.setNetworkMode('manual', slot), () => void load());
              } else {
                void act(`Mode set to ${MODE_LABELS[next]}. It resets to automatic when the glasses restart.`, () => manager.setNetworkMode(next), () => void load());
              }
            }}
          >
            {(Object.keys(MODE_LABELS) as NetworkMode[]).map((m) => (
              <option key={m} value={m}>
                {MODE_LABELS[m]}
              </option>
            ))}
          </select>
        </label>
      </div>
      {message ? <Notice tone={message.tone}>{message.text}</Notice> : null}

      <h3>Saved networks</h3>
      {net?.saved.length ? (
        <ul className="list">
          {net.saved.map((s) => (
            <li key={s.slot} className="list-row">
              <span>
                <strong>{s.ssid}</strong>
                {s.current ? <span className="tag tag-ok">current</span> : null}
                {s.phoneHotspot ? <span className="tag">phone hotspot</span> : null}
                {s.open ? <span className="tag tag-warn">open</span> : null}
              </span>
              <span className="sub">
                {s.successes} successful joins
                {s.gateway ? ` · router ${s.gateway.latencyMs} ms, ${s.gateway.lossPercent}% loss` : ''}
                {s.score !== null && s.score !== undefined ? ` · score ${s.score}` : ''}
              </span>
              {mode === 'manual' && !s.current ? (
                <button type="button" className="btn btn-small" onClick={() => void act(`Manual mode: only ${s.ssid}.`, () => manager.setNetworkMode('manual', s.slot), () => void load())}>
                  Use only this
                </button>
              ) : null}
            </li>
          ))}
        </ul>
      ) : (
        <p className="hint">{net ? 'No saved networks.' : 'Loading…'}</p>
      )}
      <p className="hint">Passwords are never shown or sent here. Networks are added on the glasses’ setup page or over USB.</p>

      {net?.scan?.networks.length ? (
        <>
          <h3>Last scan</h3>
          <ul className="list">
            {net.scan.networks.map((n) => (
              <li key={`${n.ssid}-${n.channel}`} className="list-row">
                <span>
                  {n.ssid || <em>hidden network</em>}
                  {n.saved ? <span className="tag tag-ok">saved</span> : null}
                  {!n.secured ? <span className="tag tag-warn">open</span> : null}
                </span>
                <span className={`sub tone-${signalTone(n.rssiDbm)}`}>
                  {n.rssiDbm} dBm · ch {n.channel}
                </span>
              </li>
            ))}
          </ul>
        </>
      ) : null}

      <h3>Add a network: setup mode</h3>
      <p>
        The glasses open their own WPA2 network named <span className="mono">VisionX-Setup-XXXX</span>. Its password appears on the OLED. Join that network
        with a phone or laptop, open <span className="mono">http://192.168.4.1/setup</span>, add the network, and press <em>Finish</em>.
      </p>
      {live?.setup && live.setup.phase !== 'Off' ? (
        <Notice tone="warn">
          Setup network: {live.setup.phase}
          {live.setup.ssid ? ` (${live.setup.ssid})` : ''}.
        </Notice>
      ) : null}
      <button type="button" className="btn" onClick={() => setSetupOpen(true)}>
        Open Wi-Fi setup…
      </button>

      <Dialog open={setupOpen} onClose={() => setSetupOpen(false)} title="Open the setup network?">
        <div className="stack">
          <p>
            The glasses will <strong>leave {wifi?.ssid || 'this network'}</strong> and start their setup network. This website loses the connection until
            setup is finished.
          </p>
          <ol className="steps">
            <li>Read the network name and password on the glasses’ OLED.</li>
            <li>On a phone or laptop, join that network.</li>
            <li>
              Open <span className="mono">http://192.168.4.1/setup</span> and add your network (the page works only on the setup network).
            </li>
            <li>Press Finish. The glasses join the best saved network; then come back here and press Reconnect.</li>
          </ol>
          <div className="row">
            <button
              type="button"
              className="btn btn-primary"
              onClick={() =>
                void act('The glasses are opening their setup network. Follow the steps shown on the OLED.', () => manager.openSetupNetwork(), () => setSetupOpen(false))
              }
            >
              Open setup network
            </button>
            <button type="button" className="btn" onClick={() => setSetupOpen(false)}>
              Cancel
            </button>
          </div>
        </div>
      </Dialog>
    </Panel>
  );
}
