// @ts-check
// /device/ws: browsers attach to the gateway's shared device session.
//
// The browser speaks the firmware's own protocol, so the website's
// EventSocket is unchanged: it sends {"type":"auth","token":...} first,
// receives DEVICE_CONNECTED and the device's events, and may send "ping"
// (answered here with {"event":"PONG"}). The gateway checks the token
// against the code its session uses (constant time); a different code is
// verified with the device before it replaces the session's code. Only one
// WebSocket to the ESP32 exists, however many browsers attach.

import { WebSocketServer } from 'ws';
import { hostAllowed, originAllowed } from '../security.js';
import { CLOSE } from './session.js';

export { CLOSE };

const AUTH_DEADLINE_MS = 5000;
const MAX_CLIENT_FRAME = 159; // as the firmware

/**
 * @param {import('node:http').Server[]} servers
 * @param {import('./gateway.js').DeviceGateway} gateway
 * @param {import('./session.js').DeviceSession} session
 * @param {{ hostPolicy: import('../security.js').HostPolicy, log: (line: string) => void }} options
 */
export function attachDeviceSocketProxy(servers, gateway, session, options) {
  const wss = new WebSocketServer({ noServer: true, maxPayload: 1024 });

  for (const server of servers) {
    server.on('upgrade', (req, socket, head) => {
      const path = (req.url ?? '').split('?')[0];
      if (path !== '/device/ws') return; // e.g. Vite's HMR socket in development
      if (!hostAllowed(req.headers.host, options.hostPolicy) || !originAllowed(req.headers.origin, req.headers.host)) {
        socket.write('HTTP/1.1 403 Forbidden\r\nConnection: close\r\n\r\n');
        socket.destroy();
        return;
      }
      wss.handleUpgrade(req, socket, head, (client) => handle(client));
    });
  }

  /** @param {import('ws').WebSocket} client */
  function handle(client) {
    if (!gateway.target) {
      client.close(CLOSE.notConnected, 'No VisionX selected');
      return;
    }
    let state = /** @type {'waiting' | 'checking' | 'attached' | 'closed'} */ ('waiting');
    const deadline = setTimeout(() => {
      if (state === 'waiting' || state === 'checking') client.close(CLOSE.authFailed, 'No authentication');
    }, AUTH_DEADLINE_MS + 8000); // the device check may take a few seconds

    client.on('message', async (data, isBinary) => {
      if (isBinary) return;
      const text = data.toString();
      if (text.length > MAX_CLIENT_FRAME) return;
      if (state === 'attached') {
        if (text === 'ping') client.send('{"event":"PONG"}');
        return;
      }
      if (state !== 'waiting') return;
      /** @type {string} */
      let token = '';
      try {
        const msg = JSON.parse(text);
        if (msg?.type === 'auth' && typeof msg.token === 'string') token = msg.token;
      } catch {
        /* not JSON */
      }
      state = 'checking';
      const verdict = session.codeMatches(token) ? 'ok' : await session.verifyCode(token);
      if (state !== 'checking') return; // closed meanwhile
      if (verdict === 'ok') {
        if (!session.codeMatches(token)) session.setCode(token);
        state = 'attached';
        clearTimeout(deadline);
        session.attach(client);
        return;
      }
      state = 'closed';
      clearTimeout(deadline);
      if (verdict === 'unreachable') {
        client.close(CLOSE.unreachable, 'The glasses cannot be reached');
      } else if (verdict === 'notConnected') {
        client.close(CLOSE.notConnected, 'No VisionX selected');
      } else {
        client.send('{"event":"AUTH_FAILED"}');
        client.close(CLOSE.authFailed, 'Pairing code refused');
      }
    });
    client.on('close', () => {
      clearTimeout(deadline);
      if (state === 'attached') session.detach(client);
      state = 'closed';
    });
    client.on('error', () => {
      /* reported through 'close' */
    });
  }

  return {
    close() {
      for (const client of wss.clients) client.terminate();
      wss.close();
    },
  };
}
