// @ts-check
// How to open the website from a phone: this computer's private LAN
// addresses, the URLs, and a QR code for the preferred one.

import os from 'node:os';
import QRCode from 'qrcode';
import { peerAllowed } from './security.js';

/** Private IPv4 addresses of this computer's active interfaces (not loopback). */
export function lanAddresses() {
  /** @type {string[]} */
  const out = [];
  for (const [name, list] of Object.entries(os.networkInterfaces())) {
    for (const a of list ?? []) {
      if (a.family !== 'IPv4' || a.internal) continue;
      if (!peerAllowed(a.address, true) || a.address.startsWith('169.254.')) continue;
      // Virtual adapters (VPN, Docker bridges) come after real ones.
      const virtual = /^(utun|bridge|docker|vmnet|veth|tun|tap|llw|awdl)/.test(name);
      out.push(`${virtual ? '1' : '0'}${a.address}`);
    }
  }
  return out.sort().map((s) => s.slice(1));
}

/**
 * @param {import('./config.js').ServerConfig} config
 * @param {boolean} httpsActive
 */
export async function accessInfo(config, httpsActive) {
  const host = os.hostname().toLowerCase().replace(/\.local$/, '');
  const addresses = config.access === 'lan' ? lanAddresses() : [];
  const http = config.access === 'lan' ? addresses.map((a) => `http://${a}:${config.port}/`) : [];
  const https = config.access === 'lan' && httpsActive ? addresses.map((a) => `https://${a}:${config.httpsPort}/`) : [];
  const preferred = https[0] ?? http[0] ?? null;
  return {
    mode: config.access,
    local: { http: `http://localhost:${config.port}/`, https: httpsActive ? `https://localhost:${config.httpsPort}/` : null },
    addresses,
    mdnsName: `${host}.local`,
    urls: { http, https },
    preferredUrl: preferred,
    qrSvg: preferred ? await QRCode.toString(preferred, { type: 'svg', margin: 1, errorCorrectionLevel: 'M' }) : null,
    https: httpsActive,
    caCertificateUrl: httpsActive && config.access === 'lan' && addresses[0] ? `http://${addresses[0]}:${config.port}/gateway/ca.crt` : null,
  };
}
