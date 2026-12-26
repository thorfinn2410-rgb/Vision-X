// @ts-check
// HTTP requests to the ESP32.
//
// The firmware's HTTP server accepts at most 7 sockets, and up to 4 of them
// may be WebSocket clients. The gateway therefore opens at most 3 HTTP
// connections at a time; further requests wait in the agent's queue. No
// keep-alive: an idle socket held by the gateway would be one the device
// cannot give to anyone else.

import http from 'node:http';

export const MAX_DEVICE_HTTP_SOCKETS = 3;

const agent = new http.Agent({ keepAlive: false, maxSockets: MAX_DEVICE_HTTP_SOCKETS });

export class UpstreamError extends Error {
  /** @param {'DeviceUnreachable' | 'DeviceTimeout' | 'WrongDevice'} code @param {string} message */
  constructor(code, message) {
    super(message);
    this.code = code;
  }
}

/**
 * @typedef {object} UpstreamRequest
 * @property {{ address: string, port: number }} target
 * @property {string} method
 * @property {string} path            Path and query, already validated
 * @property {Record<string, string>} [headers]
 * @property {Buffer} [body]
 * @property {number} timeoutMs       Until the response headers arrive
 */

/**
 * Sends one request. Resolves with the response stream once the headers are
 * in. The caller consumes or destroys it.
 * @param {UpstreamRequest} req
 * @returns {Promise<http.IncomingMessage>}
 */
export function deviceRequest(req) {
  return new Promise((resolve, reject) => {
    /** @type {Record<string, string>} */
    const headers = { ...(req.headers ?? {}), Connection: 'close' };
    if (req.body) headers['Content-Length'] = String(req.body.length);
    const outgoing = http.request(
      {
        host: req.target.address,
        port: req.target.port,
        method: req.method,
        path: req.path,
        headers,
        agent,
      },
      (res) => {
        clearTimeout(timer);
        resolve(res);
      },
    );
    const timer = setTimeout(() => {
      outgoing.destroy(new UpstreamError('DeviceTimeout', 'The glasses did not answer in time.'));
    }, req.timeoutMs);
    outgoing.on('error', (err) => {
      clearTimeout(timer);
      reject(err instanceof UpstreamError ? err : new UpstreamError('DeviceUnreachable', describeNetworkError(err)));
    });
    outgoing.end(req.body);
  });
}

/**
 * Reads a small JSON response (at most 64 KB).
 * @param {http.IncomingMessage} res
 * @returns {Promise<unknown>}
 */
export function readJson(res) {
  return new Promise((resolve, reject) => {
    /** @type {Buffer[]} */
    const parts = [];
    let size = 0;
    res.on('data', (chunk) => {
      size += chunk.length;
      if (size > 65536) {
        res.destroy();
        reject(new Error('Response too large'));
        return;
      }
      parts.push(chunk);
    });
    res.on('end', () => {
      try {
        resolve(JSON.parse(Buffer.concat(parts).toString('utf8')));
      } catch {
        reject(new Error('Response is not JSON'));
      }
    });
    res.on('error', reject);
  });
}

/** @param {unknown} err */
function describeNetworkError(err) {
  const code = /** @type {{ code?: string }} */ (err)?.code;
  switch (code) {
    case 'ECONNREFUSED':
      return 'The address answered, but nothing is listening on port 80. Is it the glasses?';
    case 'EHOSTUNREACH':
    case 'ENETUNREACH':
      return 'The glasses cannot be reached. Check that this computer and the glasses are on the same Wi-Fi network.';
    case 'ECONNRESET':
      return 'The glasses closed the connection.';
    default:
      return 'The glasses cannot be reached.';
  }
}

/**
 * Reads a whole response body (binary), up to maxBytes.
 * @param {http.IncomingMessage} res
 * @param {number} maxBytes
 * @returns {Promise<Buffer>}
 */
export function readBody(res, maxBytes) {
  return new Promise((resolve, reject) => {
    /** @type {Buffer[]} */
    const parts = [];
    let size = 0;
    res.on('data', (chunk) => {
      size += chunk.length;
      if (size > maxBytes) {
        res.destroy();
        reject(new Error('Response too large'));
        return;
      }
      parts.push(chunk);
    });
    res.on('end', () => resolve(Buffer.concat(parts)));
    res.on('error', reject);
    res.on('aborted', () => reject(new Error('The transfer was cut off')));
  });
}
