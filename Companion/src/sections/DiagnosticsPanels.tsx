import { useEffect, useState } from 'react';
import type { DeviceStatus } from '../api/types';
import { describeConnection } from '../components/ConnectionPill';
import { Field, Fields, Panel } from '../components/ui';
import { ago, formatBytes, formatDuration } from '../lib/format';
import { useConnection, useManager } from '../state/connection';
import { useSectionActive } from '../state/navigation';
import { FRAME_VERSION } from '../transport/ble/framing';
import { PROTOCOL_VERSION } from '../transport/BLETransport';
import type { BleLinkDiagnostics } from '../transport/types';

const orUnknown = (v: number | null | undefined, unit = '') => (v === null || v === undefined ? 'not reported' : `${v}${unit}`);

/**
 * Settings → Diagnostics: what the glasses report in GET /api/status (memory,
 * task stacks, main-loop stalls, OLED and touch health), the connection and
 * versions, counters and recent errors. "Unavailable" while not connected,
 * never zeros.
 */
export function DiagnosticsPanels() {
  const conn = useConnection();
  const manager = useManager();
  const active = useSectionActive();
  // The Bluetooth readouts are counters in this tab; re-read them every second while shown.
  const [ble, setBle] = useState<BleLinkDiagnostics | null>(() => manager.transportDiagnostics());
  useEffect(() => {
    setBle(manager.transportDiagnostics());
    if (!active || conn.transport !== 'ble') return;
    const timer = setInterval(() => setBle(manager.transportDiagnostics()), 1000);
    return () => clearInterval(timer);
  }, [manager, conn.transport, conn.phase, active]);

  const status = conn.phase === 'connected' ? conn.status : null;
  return (
    <>
      <Panel title="Diagnostics" id="diagnostics">
        <DeviceHealth status={status} statusAt={status ? conn.statusAt : null} />
      </Panel>
      {status ? (
        <>
          <ConnectionDiagnostics ble={ble} />
          {conn.transport === 'ble' ? <BluetoothLink ble={ble} /> : null}
          <DeviceCounters status={status} />
          <RecentErrors status={status} />
          <NetworkDiagnostics status={status} />
          <Inputs status={status} />
        </>
      ) : null}
    </>
  );
}

const bytes = (v: number | null | undefined, none: string) => (v === null || v === undefined ? none : formatBytes(v));

/** The v2 diagnostics block, the OLED and touch health. */
function DeviceHealth({ status, statusAt }: { status: DeviceStatus | null; statusAt: number | null }) {
  if (!status) {
    const labels = ['Internal heap', 'PSRAM', 'Task stacks (never used)', 'Main loop', 'OLED', 'Touch input', 'AI requests'];
    return (
      <>
        <Fields>
          {labels.map((l) => (
            <Field key={l} label={l} tone="muted">
              Unavailable
            </Field>
          ))}
        </Fields>
        <p className="hint">Not connected: these numbers come from the glasses’ own status and are shown once this page is paired with them.</p>
      </>
    );
  }
  const d = status.diagnostics;
  const display = status.display;
  const touch = status.input?.touch;
  const notReported = 'Not reported by this firmware (needs protocol v2, firmware 1.5 or newer)';
  return (
    <>
      <div className="grid-2">
        <Fields>
          <Field label="Internal heap" tone={d ? undefined : 'muted'}>
            {d ? (
              <>
                {formatBytes(d.internalHeapFreeBytes)} free
                <span className="sub">
                  {' '}
                  · lowest {formatBytes(d.internalHeapMinFreeBytes)} · largest block {formatBytes(d.internalLargestFreeBlockBytes)}
                </span>
              </>
            ) : (
              notReported
            )}
          </Field>
          <Field label="PSRAM" tone={d ? undefined : 'muted'}>
            {d ? bytes(d.psramFreeBytes, 'not read yet') + (d.psramFreeBytes !== null ? ' free' : '') : notReported}
          </Field>
          <Field label="Task stacks (never used)" tone={d ? undefined : 'muted'}>
            {d ? (
              <>
                loop {bytes(d.stackFreeBytes.loop, 'not running')} · HTTP {bytes(d.stackFreeBytes.http, 'not running')} · Bluetooth {bytes(d.stackFreeBytes.ble, 'not running')}
              </>
            ) : (
              notReported
            )}
          </Field>
          <Field label="Main loop" tone={!d ? 'muted' : d.loopStalls ? 'warn' : 'ok'}>
            {d ? (
              <>
                {d.loopStalls} stall{d.loopStalls === 1 ? '' : 's'} over {d.loopStallThresholdMs} ms
                <span className="sub">
                  {' '}
                  · longest pass {d.loopMaxMs} ms · watchdog {d.loopWatchdog ? 'on' : 'off'}
                </span>
              </>
            ) : (
              notReported
            )}
          </Field>
        </Fields>
        <Fields>
          <Field label="OLED" tone={display.panelFound && display.state === 'Ready' ? 'ok' : 'bad'}>
            {display.panelFound ? display.state : 'No panel answered on I2C'}
            {display.initFailures !== undefined ? (
              <span className="sub">
                {' '}
                · {display.initFailures} init failures · {display.recoveries ?? 0}/{display.recoveryAttempts ?? 0} recoveries · {display.renderFailures} render failures
              </span>
            ) : (
              <span className="sub"> · {display.renderFailures} render failures</span>
            )}
          </Field>
          <Field label="Touch input" tone={!touch ? 'muted' : touch.edgeOverflows ? 'warn' : undefined}>
            {!touch ? (
              'Not reported'
            ) : (
              <>
                {touch.state}
                {touch.edgeOverflows !== undefined ? (
                  <span className="sub">
                    {' '}
                    · {touch.edgeOverflows} edge overflows · {touch.edgesReplayed ?? 0} edges replayed · {touch.droppedEvents ?? 0} dropped · {touch.rejectedGlitches ?? 0} glitches rejected
                  </span>
                ) : (
                  <span className="sub"> · edge counters not reported by this firmware</span>
                )}
              </>
            )}
          </Field>
          <Field label="AI requests" tone={status.analysis ? undefined : 'muted'}>
            {status.analysis ? (
              <>
                {status.analysis.requests} long press{status.analysis.requests === 1 ? '' : 'es'}
                <span className="sub">
                  {' '}
                  · {status.analysis.ignoredWhileInFlight} ignored while one was running{status.analysis.inFlight ? ' · one running now' : ''}
                </span>
              </>
            ) : (
              notReported
            )}
          </Field>
          {status.storage.metadataReady !== undefined ? (
            <Field label="Card metadata" tone={status.storage.metadataReady ? 'ok' : 'warn'}>
              {status.storage.metadataReady ? 'Ready' : 'Not usable on this card'}
              <span className="sub"> · {status.storage.metadataErrors ?? 0} problems this boot</span>
            </Field>
          ) : null}
        </Fields>
      </div>
      <p className="hint">From the glasses’ status{statusAt ? `, read ${ago(Date.now(), statusAt)}` : ''}; it refreshes every 3 s while this section is shown.</p>
    </>
  );
}

function ConnectionDiagnostics({ ble }: { ble: BleLinkDiagnostics | null }) {
  const conn = useConnection();
  const link = describeConnection(conn);
  const info = conn.info;
  const age = conn.statusAt ? Math.round((Date.now() - conn.statusAt) / 1000) : null;
  const isBle = conn.transport === 'ble';
  return (
    <Panel title="Connection and versions" id="diag-connection">
      <div className="grid-2">
        <Fields>
          <Field label="Transport">{isBle ? 'Bluetooth LE (Web Bluetooth)' : 'Wi-Fi (HTTP and WebSocket through the local gateway)'}</Field>
          <Field label="Address">
            <span className="mono">{conn.address ?? 'unknown'}</span>
          </Field>
          <Field label="Connection" tone={link.tone}>
            {link.text}
            {link.detail ? <span className="sub"> · {link.detail}</span> : null}
          </Field>
          <Field label="Live events">{conn.live}</Field>
          <Field label="Authentication" tone="ok">
            Pairing code accepted
          </Field>
          <Field label="Last status">{age === null ? 'none yet' : age <= 1 ? 'just now' : `${age} s ago`}</Field>
        </Fields>
        <Fields>
          <Field label="Firmware">{conn.status?.device.firmware ?? info?.firmware ?? 'unknown'}</Field>
          <Field label="HTTP API version">{orUnknown(conn.status?.apiVersion ?? info?.apiVersion)}</Field>
          <Field label="Pairing code set on glasses">{info ? (info.pairingCodeExists ? 'yes' : 'no') : 'unknown'}</Field>
          <Field label="BLE request protocol">
            {isBle ? (
              <VersionPair website={PROTOCOL_VERSION} gatt={ble?.gattInfo?.protocol ?? null} session={ble?.sessionProtocol ?? null} />
            ) : (
              <span className="tone-muted">Bluetooth only (website: {PROTOCOL_VERSION})</span>
            )}
          </Field>
          <Field label="BLE framing">
            {isBle ? (
              <VersionPair website={FRAME_VERSION} gatt={ble?.gattInfo?.framing ?? null} session={ble?.sessionFraming ?? null} prefix="VXB" />
            ) : (
              <span className="tone-muted">Bluetooth only (website: VXB{FRAME_VERSION})</span>
            )}
          </Field>
        </Fields>
      </div>
    </Panel>
  );
}

function VersionPair({ website, gatt, session, prefix = '' }: { website: number; gatt: number | null; session: number | null; prefix?: string }) {
  const ok = gatt === website && (session === null || session === website);
  return (
    <span className={ok ? 'tone-ok' : 'tone-bad'}>
      {prefix}
      {website}
      <span className="sub">
        {' '}
        · Info {gatt === null ? 'not reported' : `${prefix}${gatt}`} · session {session === null ? 'not reported' : `${prefix}${session}`}
      </span>
    </span>
  );
}

function BluetoothLink({ ble }: { ble: BleLinkDiagnostics | null }) {
  if (!ble) return null;
  const refused = Object.entries(ble.framesRefused);
  return (
    <Panel title="Bluetooth link (this browser)" id="diag-ble">
      <div className="grid-2">
        <Fields>
          <Field label="Device">{ble.deviceName ?? 'unknown'}</Field>
          <Field label="Negotiated MTU">{orUnknown(ble.gattInfo?.mtu, ' bytes')}</Field>
          <Field label="Frame size">{orUnknown(ble.maxFrame, ' bytes (header included)')}</Field>
          <Field label="Link losses">{ble.linkLosses}</Field>
          <Field label="Requests sent">
            {ble.requestsSent}
            <span className="sub"> · {ble.framesSent} frames</span>
          </Field>
        </Fields>
        <Fields>
          <Field label="Responses">
            {ble.responsesOk} ok<span className="sub"> · {ble.responsesFailed} errors</span>
          </Field>
          <Field label="Timeouts" tone={ble.timeouts ? 'warn' : undefined}>
            {ble.timeouts}
          </Field>
          <Field label="FramingError from glasses" tone={ble.framingErrorsFromDevice ? 'warn' : undefined}>
            {ble.framingErrorsFromDevice}
          </Field>
          <Field label="Frames received">
            {ble.framesReceived}
            <span className="sub"> · {ble.messagesReceived} messages</span>
          </Field>
          <Field label="Frames refused here" tone={refused.length ? 'warn' : undefined}>
            {refused.length === 0 ? 'none' : refused.map(([why, n]) => `${why} ${n}`).join(', ')}
          </Field>
        </Fields>
      </div>
      <p className="hint">
        Counted by this tab since it connected. The glasses’ own transfer counters (frames dropped, messages not sent) are written to their USB
        serial log only; the firmware API does not report them.
      </p>
    </Panel>
  );
}

function DeviceCounters({ status }: { status: DeviceStatus }) {
  const d = status.device;
  const clients = status.network?.clients;
  return (
    <Panel title="Device counters" id="diag-counters">
      <div className="grid-2">
        <Fields>
          <Field label="State">{d.state}</Field>
          <Field label="Uptime">{formatDuration(d.uptimeMs)}</Field>
          <Field label="Photos saved">{d.photosSaved}</Field>
          <Field label="Capture failures" tone={d.captureFailures ? 'warn' : undefined}>
            {d.captureFailures}
          </Field>
          <Field label="Save failures" tone={d.saveFailures ? 'warn' : undefined}>
            {d.saveFailures}
          </Field>
          <Field label="Requests rejected">{d.requestsRejected}</Field>
        </Fields>
        <Fields>
          <Field label="OLED frames">
            {status.display.framesPresented}
            <span className="sub"> · {status.display.renderFailures} render failures</span>
          </Field>
          <Field label="Errors since boot" tone={status.errors.criticals ? 'bad' : status.errors.errors ? 'warn' : undefined}>
            {status.errors.criticals} critical · {status.errors.errors} errors · {status.errors.warnings} warnings
          </Field>
          <Field label="WebSocket clients">{orUnknown(clients?.webSocket)}</Field>
          <Field label="Bluetooth client">{clients?.bluetooth === undefined ? 'not reported' : clients.bluetooth ? 'authenticated' : 'none'}</Field>
          <Field label="Last HTTP request">{clients?.lastRequestAgeMs === null || clients?.lastRequestAgeMs === undefined ? 'none' : `${formatDuration(clients.lastRequestAgeMs)} ago`}</Field>
        </Fields>
      </div>
    </Panel>
  );
}

function RecentErrors({ status }: { status: DeviceStatus }) {
  const recent = status.errors.recent;
  return (
    <Panel title="Recent device errors" id="diag-errors">
      {recent.length === 0 ? (
        <p className="hint">The glasses report no recent errors.</p>
      ) : (
        <div className="table-wrap">
          <table className="table">
            <thead>
              <tr>
                <th scope="col">#</th>
                <th scope="col">Uptime</th>
                <th scope="col">Source</th>
                <th scope="col">Severity</th>
                <th scope="col">Event</th>
                <th scope="col">Code</th>
              </tr>
            </thead>
            <tbody>
              {recent.map((r) => (
                <tr key={r.sequence}>
                  <td className="mono">{r.sequence}</td>
                  <td className="mono">{formatDuration(r.timeMs)}</td>
                  <td>{r.source}</td>
                  <td className={r.severity === 'Critical' ? 'tone-bad' : r.severity === 'Error' ? 'tone-warn' : undefined}>{r.severity}</td>
                  <td>{r.event}</td>
                  <td className="mono">
                    {r.codeName || r.code}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}
    </Panel>
  );
}

function NetworkDiagnostics({ status }: { status: DeviceStatus }) {
  const n = status.network;
  if (!n) {
    return (
      <Panel title="Wi-Fi link" id="diag-wifi">
        <p className="hint">Not reported by this firmware.</p>
      </Panel>
    );
  }
  return (
    <Panel title="Wi-Fi link" id="diag-wifi">
      <div className="grid-2">
        <Fields>
          <Field label="State" tone={n.wifi.connected ? 'ok' : 'warn'}>
            {n.wifi.state}
          </Field>
          <Field label="Network">{n.wifi.ssid || 'none'}</Field>
          <Field label="IP address">
            <span className="mono">{n.wifi.ipv4 || 'none'}</span>
          </Field>
          <Field label="Signal">{n.wifi.rssiDbm === null ? 'not connected' : `${n.wifi.rssiDbm} dBm · channel ${n.wifi.channel}`}</Field>
          <Field label="Connected for">{formatDuration(n.wifi.connectedForMs)}</Field>
          <Field label="Reconnects">
            {n.wifi.reconnectCount}
            {n.wifi.lastError !== 'None' ? <span className="sub"> · last error {n.wifi.lastError}</span> : null}
          </Field>
        </Fields>
        <Fields>
          <Field label="Network mode">{n.selection.mode}</Field>
          <Field label="Policy">{n.selection.policyState}</Field>
          <Field label="Router">
            {n.gateway.known ? `${n.gateway.latencyMs} ms · ${n.gateway.lossPercent}% loss` : 'not measured yet'}
          </Field>
          <Field label="Internet">{n.internet.state}</Field>
          <Field label="mDNS">{n.mdns.active ? <span className="mono">{n.mdns.hostname}</span> : 'not active (retried while connected)'}</Field>
          <Field label="Setup network">{n.setup ? `${n.setup.phase}${n.setup.ssid ? ` · ${n.setup.ssid}` : ''}` : 'not reported'}</Field>
        </Fields>
      </div>
    </Panel>
  );
}

function Inputs({ status }: { status: DeviceStatus }) {
  const input = status.input;
  if (!input) return null;
  return (
    <Panel title="Inputs" id="diag-inputs">
      <Fields>
        <Field label="Touch">
          {input.touch.state}
          {input.touch.lastError !== 'None' ? <span className="sub"> · {input.touch.lastError}</span> : null}
          {input.touch.polarityProvisional ? <span className="sub"> · polarity provisional</span> : null}
        </Field>
        <Field label="Gestures">{input.touch.gestures}</Field>
        <Field label="Encoder">
          position {input.encoder.position}
          <span className="sub"> · {input.encoder.pressed ? 'pressed' : 'released'}</span>
        </Field>
      </Fields>
    </Panel>
  );
}
