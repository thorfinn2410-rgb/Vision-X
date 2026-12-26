// @ts-check
// Request checks for the website's own origin.
//
// - Host check: defeats DNS rebinding. Only this computer's own names and
//   addresses are accepted in the Host header (localhost, its current
//   interface addresses, <hostname>.local, VISIONX_ALLOWED_HOSTS), so a page
//   on another site cannot reach the gateway under a domain it controls.
// - Network check: in LAN mode the server listens on all interfaces, but a
//   connection must come from this computer or a private/link-local address.
//   Connections from public addresses are dropped before HTTP is parsed.
// - Origin check: a state-changing request or WebSocket from another site's
//   page is refused.
// - CSRF: every state-changing request must carry `X-VisionX-Request: 1`.
//   Browsers cannot send a custom header cross-site without a CORS
//   preflight, and this server never answers one (no CORS at all).

import net from 'node:net';
import os from 'node:os';

export const CSRF_HEADER = 'x-visionx-request';

/**
 * @typedef {object} HostPolicy
 * @property {string[]} allowedHosts   extra names from VISIONX_ALLOWED_HOSTS
 * @property {() => Set<string>} [localNames]  this computer's names and addresses (tests inject)
 */

let cachedNames = /** @type {{ at: number, names: Set<string> } | null} */ (null);

/** This computer's names and interface addresses (refreshed every 10 s: DHCP can change them). */
export function localNames() {
  const now = Date.now();
  if (cachedNames && now - cachedNames.at < 10_000) return cachedNames.names;
  const names = new Set(['localhost', '127.0.0.1', '::1']);
  const host = os.hostname().toLowerCase();
  names.add(host);
  names.add(host.endsWith('.local') ? host : `${host}.local`);
  for (const list of Object.values(os.networkInterfaces())) {
    for (const a of list ?? []) names.add(a.address.toLowerCase().split('%')[0]);
  }
  cachedNames = { at: now, names };
  return names;
}

/** @param {string} hostHeader */
export function hostnameOf(hostHeader) {
  let hostname = hostHeader.toLowerCase();
  if (hostname.startsWith('[')) return hostname.slice(1, hostname.indexOf(']'));
  if (hostname.includes(':')) return hostname.slice(0, hostname.lastIndexOf(':'));
  return hostname;
}

/**
 * @param {string | undefined} hostHeader
 * @param {HostPolicy} policy
 */
export function hostAllowed(hostHeader, policy) {
  if (!hostHeader || !/^[a-z0-9.:[\]-]+$/i.test(hostHeader)) return false;
  const hostname = hostnameOf(hostHeader);
  if (net.isIPv4(hostname) && hostname.startsWith('127.')) return true;
  return (policy.localNames ?? localNames)().has(hostname) || policy.allowedHosts.includes(hostname);
}

/**
 * Whether a peer address may use the server: loopback always; in LAN mode
 * also private IPv4 (RFC 1918), link-local, and IPv6 unique-local/link-local.
 * @param {string | undefined} address
 * @param {boolean} lan
 */
export function peerAllowed(address, lan) {
  if (!address) return false;
  let a = address.toLowerCase();
  if (a.startsWith('::ffff:')) a = a.slice(7);
  if (a === '::1' || (net.isIPv4(a) && a.startsWith('127.'))) return true;
  if (!lan) return false;
  if (net.isIPv4(a)) {
    const [x, y] = a.split('.').map(Number);
    return x === 10 || (x === 172 && y >= 16 && y <= 31) || (x === 192 && y === 168) || (x === 169 && y === 254);
  }
  return /^(fe[89ab][0-9a-f]|f[cd][0-9a-f]{2}):/.test(a);
}

/**
 * True when there is no Origin header (same-origin GET, curl) or the Origin
 * is this server itself.
 * @param {string | undefined} origin
 * @param {string | undefined} hostHeader
 */
export function originAllowed(origin, hostHeader) {
  if (!origin) return true;
  if (!hostHeader) return false;
  return origin === `http://${hostHeader}` || origin === `https://${hostHeader}`;
}

/** @param {HostPolicy} policy */
export function requestGuard(policy) {
  /**
   * @param {import('express').Request} req
   * @param {import('express').Response} res
   * @param {import('express').NextFunction} next
   */
  return (req, res, next) => {
    if (!hostAllowed(req.headers.host, policy)) {
      res.status(403).json(errorBody('HostNotAllowed', 'This host name is not allowed. Open the site via localhost, this computer\'s IP address or its .local name.'));
      return;
    }
    const unsafe = req.method !== 'GET' && req.method !== 'HEAD';
    if (unsafe && !originAllowed(req.headers.origin, req.headers.host)) {
      res.status(403).json(errorBody('CrossOrigin', 'Requests from other websites are refused.'));
      return;
    }
    if (unsafe && req.headers[CSRF_HEADER] !== '1') {
      res.status(403).json(errorBody('MissingRequestHeader', 'State-changing requests need the X-VisionX-Request header.'));
      return;
    }
    next();
  };
}

/**
 * Runs after requestGuard, so the Host header is a validated name or IP.
 * The WebSocket origin is listed explicitly: older Safari versions do not
 * match ws: URLs against 'self'.
 * @param {import('express').Request} req
 * @param {import('express').Response} res
 * @param {import('express').NextFunction} next
 */
export function securityHeaders(req, res, next) {
  const host = /^[a-z0-9.:[\]-]+$/i.test(req.headers.host ?? '') ? req.headers.host : '';
  const sockets = host ? ` ws://${host} wss://${host}` : '';
  res.setHeader('X-Content-Type-Options', 'nosniff');
  res.setHeader('Referrer-Policy', 'no-referrer');
  res.setHeader('X-Frame-Options', 'DENY');
  res.setHeader(
    'Content-Security-Policy',
    [
      "default-src 'self'",
      "script-src 'self'",
      "style-src 'self'",
      // Style attributes only (not <style> or style sheets): WebKit's own
      // <select> control sets one internally and Safari reports it otherwise.
      "style-src-attr 'unsafe-inline'",
      "img-src 'self' blob: data:",
      "media-src 'self' blob:",
      `connect-src 'self'${sockets}`,
      "font-src 'self'",
      "worker-src 'self'",
      "manifest-src 'self'",
      "object-src 'none'",
      "base-uri 'none'",
      "frame-ancestors 'none'",
      "form-action 'self'",
    ].join('; '),
  );
  next();
}

/**
 * The website's error envelope (the same shape as the firmware's).
 * @param {string} code @param {string} message @param {Record<string, unknown>} [extra]
 */
export function errorBody(code, message, extra = {}) {
  return { error: { code, message, ...extra } };
}
