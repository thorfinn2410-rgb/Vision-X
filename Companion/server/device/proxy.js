// @ts-check
// /device/api/* → the ESP32's /api/*.
//
// Only the firmware 1.2 endpoints listed below are forwarded, each with its
// own method, query keys and timeout. The gateway is not a general proxy: any
// other path gets 404 NotProxied. The setup-network endpoints (/setup,
// /api/setup/*) are not forwarded: the firmware accepts them only from a
// device joined to its own setup network.

import express from 'express';
import { errorBody } from '../security.js';
import { deviceRequest, UpstreamError } from './upstream.js';

/**
 * @typedef {object} Route
 * @property {'GET' | 'POST'} method
 * @property {RegExp} path
 * @property {string[]} [query]      Query keys passed on (digits only)
 * @property {number} [timeoutMs]    Until the device's response headers arrive
 * @property {'json' | 'binary' | 'none'} [body]
 */

/** @type {Route[]} */
export const ROUTES = [
  { method: 'GET', path: /^\/api\/info$/ },
  { method: 'GET', path: /^\/api\/status$/ },
  { method: 'GET', path: /^\/api\/network$/ },
  { method: 'GET', path: /^\/api\/photos$/, query: ['before', 'after', 'limit', 'offset'] },
  { method: 'GET', path: /^\/api\/photos\/[1-9]\d{0,5}$/, timeoutMs: 15000 },
  { method: 'GET', path: /^\/api\/videos$/, query: ['before', 'after', 'limit'] },
  { method: 'GET', path: /^\/api\/videos\/[1-9]\d{0,5}$/, timeoutMs: 15000 },
  // The firmware answers a capture after the save, within 18 s.
  { method: 'POST', path: /^\/api\/capture$/, timeoutMs: 22000, body: 'none' },
  { method: 'POST', path: /^\/api\/video\/start$/, timeoutMs: 12000, body: 'json' },
  { method: 'POST', path: /^\/api\/video\/stop$/, body: 'none' },
  { method: 'POST', path: /^\/api\/display$/, body: 'json' },
  { method: 'POST', path: /^\/api\/display\/bitmap$/, query: ['pages', 'durationMs'], body: 'binary' },
  { method: 'POST', path: /^\/api\/network\/mode$/, body: 'json' },
  { method: 'POST', path: /^\/api\/network\/scan$/, body: 'none' },
  { method: 'POST', path: /^\/api\/network\/internet-check$/, body: 'none' },
  { method: 'POST', path: /^\/api\/network\/setup$/, body: 'none' },
];

const DEFAULT_TIMEOUT_MS = 8000;
// The firmware refuses JSON bodies over 1.5 KB; 8 bitmap pages are 8 KB.
const MAX_JSON_BODY = 1536;
const MAX_BINARY_BODY = 8 * 1024;
// Pairing codes: 24 characters, optionally with dashes. Anything else is not
// forwarded, and the device then answers 401.
const BEARER = /^Bearer [A-Za-z0-9-]{1,64}$/;
const PASSED_RESPONSE_HEADERS = [
  'content-type',
  'content-disposition',
  'etag',
  'cache-control',
  'retry-after',
  'www-authenticate',
];

/**
 * @param {string} method @param {string} path
 * @returns {Route | undefined}
 */
export function findRoute(method, path) {
  return ROUTES.find((r) => r.method === method && r.path.test(path));
}

/**
 * Rebuilds the query from the route's allowed keys; values must be digits.
 * @param {Route} route @param {URLSearchParams} params
 * @returns {string | null} "?a=1&b=2", "" or null when a value is invalid
 */
export function sanitizeQuery(route, params) {
  const out = new URLSearchParams();
  for (const key of route.query ?? []) {
    const value = params.get(key);
    if (value === null) continue;
    if (!/^\d{1,7}$/.test(value)) return null;
    out.set(key, value);
  }
  const text = out.toString();
  return text ? `?${text}` : '';
}

/**
 * @param {import('./gateway.js').DeviceGateway} gateway
 * @param {(line: string) => void} log
 * @param {{ blocked?: () => string | null }} [options]  blocked: why a pairing code must not be forwarded now (other glasses at the address)
 */
export function deviceProxy(gateway, log, options = {}) {
  const router = express.Router();
  router.use(express.raw({ type: () => true, limit: MAX_BINARY_BODY }));

  router.all(/^\/api\/.*/, async (req, res) => {
    const url = new URL(req.originalUrl, 'http://gateway');
    const path = url.pathname.replace(/^\/device/, '');
    const route = findRoute(req.method, path);
    if (!route) {
      res.status(404).json(errorBody('NotProxied', `${req.method} ${path} is not a VisionX API endpoint this website uses.`));
      return;
    }
    const target = gateway.target;
    if (!target) {
      res.status(409).json(errorBody('NotConnected', 'No VisionX is selected. Connect to the glasses first.'));
      return;
    }
    const query = sanitizeQuery(route, url.searchParams);
    if (query === null) {
      res.status(400).json(errorBody('InvalidArgument', 'Query values must be whole numbers.'));
      return;
    }

    /** @type {Record<string, string>} */
    const headers = {};
    const auth = req.headers.authorization;
    const blocked = options.blocked?.() ?? null;
    if (auth && blocked) {
      res.status(409).json(errorBody('WrongDevice', blocked));
      return;
    }
    if (auth && BEARER.test(auth)) headers.Authorization = auth;
    const ifNoneMatch = req.headers['if-none-match'];
    if (typeof ifNoneMatch === 'string' && /^"[\w-]{1,40}"$/.test(ifNoneMatch)) headers['If-None-Match'] = ifNoneMatch;

    /** @type {Buffer | undefined} */
    let body;
    const raw = Buffer.isBuffer(req.body) ? req.body : Buffer.alloc(0);
    if (route.body === 'json') {
      if (raw.length > MAX_JSON_BODY) {
        res.status(413).json(errorBody('PayloadTooLarge', 'The request body is larger than the glasses accept (1.5 KB).'));
        return;
      }
      body = raw;
      headers['Content-Type'] = 'application/json';
    } else if (route.body === 'binary') {
      body = raw;
      headers['Content-Type'] = 'application/octet-stream';
    } else if (route.body === 'none') {
      body = Buffer.alloc(0);
    }

    const started = Date.now();
    /** @type {import('node:http').IncomingMessage} */
    let upstream;
    try {
      upstream = await deviceRequest({
        target,
        method: req.method,
        path: path + query,
        headers,
        body,
        timeoutMs: route.timeoutMs ?? DEFAULT_TIMEOUT_MS,
      });
    } catch (err) {
      const e = err instanceof UpstreamError ? err : new UpstreamError('DeviceUnreachable', 'The glasses cannot be reached.');
      log(`${req.method} ${path} -> ${e.code} (${Date.now() - started} ms)`);
      if (e.code === 'DeviceUnreachable') void gateway.refreshAddress();
      res.status(e.code === 'DeviceTimeout' ? 504 : 502).json(errorBody(e.code, e.message));
      return;
    }
    log(`${req.method} ${path} -> ${upstream.statusCode} (${Date.now() - started} ms)`);

    res.status(upstream.statusCode ?? 502);
    for (const name of PASSED_RESPONSE_HEADERS) {
      const value = upstream.headers[name];
      if (typeof value === 'string') res.setHeader(name, value);
    }
    if (!upstream.headers['cache-control']) res.setHeader('Cache-Control', 'no-store');
    res.on('close', () => {
      if (!res.writableFinished) upstream.destroy();
    });
    // A file that changes while it is sent makes the device close the
    // connection; the browser then sees a cut response, not a complete one.
    upstream.on('error', () => res.destroy());
    upstream.pipe(res);
  });

  return router;
}
