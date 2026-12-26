// @ts-check
// The gateway's connection to one VisionX: which device it talks to, and
// whether that address really is a VisionX V1 (GET /api/info, public).
// The pairing code is never held here: each browser request carries it.

import { resolveTarget } from './target.js';
import { deviceRequest, readJson, UpstreamError } from './upstream.js';

/**
 * @typedef {object} DeviceInfo
 * @property {string} name
 * @property {number} apiVersion          1 (firmware 1.2-1.4) or 2 (1.5, protocol v2)
 * @property {string} firmware
 * @property {boolean} authRequired
 * @property {boolean} pairingCodeExists
 * @property {string | null} deviceId     "vx-" + 12 hex digits (v2; also sent by Part 1 1.4.x firmware)
 * @property {string | null} cardId       16 hex digits, null without a microSD card (v2)
 * @property {string | null} bootId       8 hex digits, new on every boot
 * @property {number | null} displayWindowPages  pages one POST /api/display window may carry (v2)
 * @property {string[]} features          e.g. range, crc32, mediaIndex, after, analysisGuard
 * @property {{ valid: boolean, epochMs: number | null } | null} time
 * @property {'v2' | 'v1'} mode           v1: reduced mode (no CRC, no resume, address-based library keys)
 * @property {string | null} warning      shown to the user in reduced mode
 */

export class NotVisionXError extends Error {
  code = 'NotVisionX';
}

const DEVICE_ID = /^vx-[0-9a-f]{12}$/;
const CARD_ID = /^[0-9a-f]{16}$/;
const BOOT_ID = /^[0-9a-f]{8}$/;

/** @param {unknown} v @param {RegExp} re */
const idOr = (v, re) => (typeof v === 'string' && re.test(v) ? v : null);

/**
 * @param {unknown} body
 * @returns {DeviceInfo}
 */
export function parseInfo(body) {
  const info = /** @type {Record<string, any>} */ (body ?? {});
  if (info.name !== 'VisionX V1') {
    throw new NotVisionXError('This address answered, but it is not a VisionX V1 (GET /api/info has a different name).');
  }
  if (info.apiVersion !== 1 && info.apiVersion !== 2) {
    throw new NotVisionXError(`This VisionX uses API version ${String(info.apiVersion)}; this website supports versions 1 and 2.`);
  }
  const firmware = typeof info.firmware === 'string' ? info.firmware.slice(0, 40) : 'unknown';
  const deviceId = idOr(info.deviceId, DEVICE_ID);
  const features = Array.isArray(info.features) ? info.features.filter((f) => typeof f === 'string' && /^[A-Za-z0-9]{1,32}$/.test(f)).slice(0, 32) : [];
  const v2 = info.apiVersion === 2 && deviceId !== null;
  const pages = Number(info.displayWindowPages);
  const time = info.time && typeof info.time === 'object'
    ? { valid: info.time.valid === true, epochMs: Number.isFinite(info.time.epochMs) ? Number(info.time.epochMs) : null }
    : null;
  return {
    name: info.name,
    apiVersion: info.apiVersion,
    firmware,
    authRequired: info.authRequired !== false,
    pairingCodeExists: info.pairingCodeExists === true,
    deviceId,
    cardId: idOr(info.cardId, CARD_ID),
    bootId: idOr(info.bootId, BOOT_ID),
    displayWindowPages: Number.isInteger(pages) && pages >= 1 && pages <= 64 ? pages : null,
    features,
    time,
    mode: v2 ? 'v2' : 'v1',
    warning: v2
      ? null
      : info.apiVersion === 2
        ? 'The glasses report API version 2 without a valid deviceId. Sync runs in reduced mode (no CRC check, no resumed downloads, files keyed by the address).'
        : `These glasses run firmware ${firmware} (device API version 1). Sync runs in reduced mode: no CRC check, no resumed downloads, and files are keyed by the address, so changing between the IP address and visionx.local downloads them again. Update the firmware to 1.5.0.`,
  };
}

/** The address used when none is saved. */
export const DEFAULT_DEVICE = 'visionx.local';

export class DeviceGateway {
  /** @param {{ allowLoopbackDevice: boolean, deviceAllowlist: string[] }} options */
  constructor(options) {
    this.options = options;
    /** @type {import('./target.js').DeviceTarget | null} */
    this.target = null;
    /** @type {DeviceInfo | null} */
    this.info = null;
    /** @type {Set<() => void>} */
    this.disconnectListeners = new Set();
  }

  /**
   * Validates the address, asks it for /api/info, and makes it the target.
   * @param {string} input
   * @param {(host: string) => Promise<string>} [resolve]
   */
  async connect(input, resolve) {
    const target = await resolveTarget(input || DEFAULT_DEVICE, this.options, resolve);
    const info = await fetchInfo(target);
    if (this.target && (this.target.address !== target.address || this.target.port !== target.port)) {
      this.closeSessions();
    }
    this.target = target;
    this.info = info;
    return { target, info };
  }

  /**
   * Re-resolves a host name (an mDNS address can change when the glasses
   * join another network, or get a new DHCP lease). Keeps the old target on
   * failure. Called before every reconnect attempt.
   */
  async refreshAddress() {
    if (!this.target) return;
    const target = this.target;
    try {
      const next = await resolveTarget(target.label, this.options);
      if (this.target === target) this.target = next;
    } catch {
      /* keep the last known address */
    }
  }

  /**
   * Asks the current target for /api/info again (public, no pairing code):
   * the bootId changes after a reboot, the cardId after a card change, and
   * the deviceId tells whether these are still the paired glasses.
   * @returns {Promise<DeviceInfo>}
   */
  async refreshInfo() {
    const target = this.target;
    if (!target) throw new UpstreamError('DeviceUnreachable', 'No VisionX is selected.');
    const info = await fetchInfo(target);
    if (this.target === target) this.info = info;
    return info;
  }

  disconnect() {
    this.closeSessions();
    this.target = null;
    this.info = null;
  }

  closeSessions() {
    for (const listener of this.disconnectListeners) listener();
  }

  /** @param {() => void} listener */
  onDisconnect(listener) {
    this.disconnectListeners.add(listener);
    return () => this.disconnectListeners.delete(listener);
  }
}

/** @param {import('./target.js').DeviceTarget} target @returns {Promise<DeviceInfo>} */
async function fetchInfo(target) {
  const res = await deviceRequest({ target, method: 'GET', path: '/api/info', timeoutMs: 5000 });
  if (res.statusCode !== 200) {
    res.resume();
    throw new NotVisionXError(`The address answered GET /api/info with HTTP ${res.statusCode}; it is not a VisionX V1.`);
  }
  let body;
  try {
    body = await readJson(res);
  } catch {
    throw new NotVisionXError('The address answered, but not with VisionX device information.');
  }
  return parseInfo(body);
}

export { UpstreamError };
