// @ts-check
// Device address validation. The gateway forwards requests only to a VisionX
// on the local network, never to an arbitrary host: the address must be a
// private IPv4 address, or a name (*.local or an allowlisted name) that
// resolves to one. Requests then go to the resolved address, so a later DNS
// change cannot redirect them.

import { lookup } from 'node:dns/promises';
import net from 'node:net';

export class TargetError extends Error {
  /** @param {string} code @param {string} message */
  constructor(code, message) {
    super(message);
    this.code = code;
  }
}

/**
 * @typedef {object} DeviceTarget
 * @property {string} label    What the user typed, normalized (e.g. "visionx.local")
 * @property {string} address  Resolved IPv4 address
 * @property {number} port
 */

/** @param {string} ip */
export function isPrivateIpv4(ip) {
  if (!net.isIPv4(ip)) return false;
  const [a, b] = ip.split('.').map(Number);
  return (
    a === 10 ||
    (a === 172 && b >= 16 && b <= 31) ||
    (a === 192 && b === 168) ||
    (a === 169 && b === 254) // link-local
  );
}

/** @param {string} ip */
function isLoopbackIpv4(ip) {
  return net.isIPv4(ip) && ip.startsWith('127.');
}

const HOSTNAME = /^(?=.{1,253}$)([a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?)(\.[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?)*$/;

/**
 * Parses "192.168.1.23", "http://visionx.local/", "visionx.local:80".
 * Ports other than 80 are accepted only for a loopback test device.
 * @param {string} input
 * @param {{ allowLoopbackDevice: boolean }} options
 * @returns {{ host: string, port: number }}
 */
export function parseTarget(input, options) {
  let text = String(input ?? '').trim().toLowerCase();
  if (!text) throw new TargetError('InvalidAddress', 'Enter the glasses’ IP address or visionx.local.');
  text = text.replace(/^http:\/\//, '').replace(/\/+$/, '');
  if (/[/?#@\s\\]/.test(text) || text.startsWith('https:')) {
    throw new TargetError('InvalidAddress', 'Enter only an IP address or host name, such as 192.168.1.23.');
  }
  let host = text;
  let port = 80;
  const colon = text.lastIndexOf(':');
  if (colon !== -1) {
    host = text.slice(0, colon);
    const p = Number(text.slice(colon + 1));
    if (!Number.isInteger(p) || p < 1 || p > 65535) {
      throw new TargetError('InvalidAddress', 'The port number is not valid.');
    }
    port = p;
  }
  const loopback = isLoopbackIpv4(host) || host === 'localhost';
  if (port !== 80 && !(loopback && options.allowLoopbackDevice)) {
    throw new TargetError('InvalidAddress', 'The VisionX firmware serves its API on port 80 only.');
  }
  if (!net.isIPv4(host) && !HOSTNAME.test(host)) {
    throw new TargetError('InvalidAddress', `“${host}” is not an IPv4 address or host name.`);
  }
  return { host, port };
}

/**
 * @param {string} input
 * @param {{ allowLoopbackDevice: boolean, deviceAllowlist: string[] }} options
 * @param {(host: string) => Promise<string>} [resolve]  IPv4 lookup (tests inject one)
 * @returns {Promise<DeviceTarget>}
 */
export async function resolveTarget(input, options, resolve = defaultResolve) {
  const { host, port } = parseTarget(input, options);
  const label = port === 80 ? host : `${host}:${port}`;
  const allowedAddress = (/** @type {string} */ ip) =>
    isPrivateIpv4(ip) || (options.allowLoopbackDevice && isLoopbackIpv4(ip));

  if (net.isIPv4(host)) {
    if (!allowedAddress(host)) {
      throw new TargetError(
        'AddressNotAllowed',
        `${host} is not a private network address. The gateway only talks to devices on your local network (10.x, 172.16–31.x, 192.168.x, 169.254.x).`,
      );
    }
    return { label, address: host, port };
  }
  const nameAllowed =
    host.endsWith('.local') ||
    options.deviceAllowlist.includes(host) ||
    (host === 'localhost' && options.allowLoopbackDevice);
  if (!nameAllowed) {
    throw new TargetError(
      'AddressNotAllowed',
      `Use the glasses’ IP address or visionx.local. Other names must be listed in VISIONX_DEVICE_ALLOWLIST.`,
    );
  }
  let address;
  try {
    address = await resolve(host);
  } catch {
    throw new TargetError(
      'NameNotFound',
      host.endsWith('.local')
        ? `${host} was not found. mDNS may be blocked on this network; enter the IP address shown on the glasses instead.`
        : `${host} was not found.`,
    );
  }
  if (!allowedAddress(address)) {
    throw new TargetError('AddressNotAllowed', `${host} resolves to ${address}, which is not a private network address.`);
  }
  return { label, address, port };
}

/** @param {string} host */
async function defaultResolve(host) {
  const result = await lookup(host, { family: 4 });
  return result.address;
}
