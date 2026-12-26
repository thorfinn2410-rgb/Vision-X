import { useEffect, useState } from 'react';
import { getAccessInfo, type AccessInfo } from '../api/gateway';
import { Notice, Panel } from '../components/ui';

/** Settings: how to open this website on a phone (LAN mode, QR code, HTTPS). */
export function AccessPanel() {
  const [info, setInfo] = useState<AccessInfo | null>(null);
  const [error, setError] = useState<string | null>(null);

  useEffect(() => {
    getAccessInfo().then(setInfo, (err: Error) => setError(err.message));
  }, []);

  const secure = typeof window !== 'undefined' && window.isSecureContext;
  return (
    <Panel title="Open on your phone" id="access">
      {error ? <Notice tone="bad">{error}</Notice> : null}
      {!info ? null : info.mode === 'local' ? (
        <>
          <p>The website is open to this computer only.</p>
          <p className="hint">
            To use it from a phone on the same Wi-Fi, put <code>VISIONX_ACCESS=lan</code> in the <code>.env</code> file and restart the server (or reinstall
            the LaunchAgent). It then accepts connections from private network addresses only, never from the internet.
          </p>
        </>
      ) : (
        <>
          {info.qrSvg && info.preferredUrl ? (
            <div className="qr">
              <img src={`data:image/svg+xml;charset=utf-8,${encodeURIComponent(info.qrSvg)}`} alt={`QR code for ${info.preferredUrl}`} width={180} height={180} />
              <div className="stack">
                <p>Scan with the phone’s camera, or open:</p>
                <p className="mono break">{info.preferredUrl}</p>
                {[...info.urls.https, ...info.urls.http]
                  .filter((u) => u !== info.preferredUrl)
                  .map((u) => (
                    <p key={u} className="mono sub break">
                      {u}
                    </p>
                  ))}
              </div>
            </div>
          ) : (
            <Notice tone="warn">No private network address was found on this computer. Is it connected to Wi-Fi?</Notice>
          )}
          <p className="hint">The phone must be on the same Wi-Fi network as this computer. The glasses’ pairing code is needed on the phone too.</p>
          {info.https ? (
            <p className="hint">
              HTTPS is on. The phone must trust this computer’s local certificate authority once:{' '}
              {info.caCertificateUrl ? (
                <a href={info.caCertificateUrl} download>
                  download the CA certificate
                </a>
              ) : (
                'download it from /gateway/ca.crt'
              )}{' '}
              and install it (README: “HTTPS on a phone”).
            </p>
          ) : (
            <p className="hint">
              Over plain http:// a phone treats this page as insecure: Web Bluetooth and “Add to Home Screen as app” are not available, and the pairing code
              crosses the Wi-Fi unencrypted. Run <code>npm run cert</code> and set <code>VISIONX_HTTPS=1</code> for HTTPS.
            </p>
          )}
        </>
      )}
      {info && !secure ? <p className="hint">This page itself is not a secure context, so Web Bluetooth is unavailable here.</p> : null}
    </Panel>
  );
}
