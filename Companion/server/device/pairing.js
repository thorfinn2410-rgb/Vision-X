// @ts-check
// The remembered pairing ("remember this pairing on this computer"): which
// glasses (address label and deviceId) and their pairing code, so the gateway
// reconnects after a restart without asking for the code again.
//
//   macOS   the code is a generic password in the login Keychain (service
//           "VisionX Companion AI", account "visionx-pairing"), written
//           through server/ai/credentials.js (the code goes to `security` on
//           stdin, never in an argument list). pairing.json (mode 0600) in
//           the state folder holds only the address label and the deviceId.
//   other   (non-macOS, VISIONX_CREDENTIAL_STORE=file, tests, or the Keychain
//           failing) credential.json {device, code, deviceId}, mode 0600 in
//           a 0700 folder, as in 1.0.
//
// Migration: a credential.json written by 1.0 is copied into the Keychain,
// read back, and deleted only when the read-back matches. If the Keychain
// cannot be used the file stays and is used as before.
// The Keychain is touched only when a pairing is stored, migrated or loaded
// (pairing.json or credential.json present): a fresh state folder never
// reads or writes it.
// The code is never logged and never sent to the browser except through
// POST /gateway/pairing/restore (loopback only).

import fs from 'node:fs';
import path from 'node:path';

export const PAIRING_ACCOUNT = /** @type {const} */ ('visionx-pairing');

/** @typedef {{ device: string, code: string, deviceId: string | null }} Pairing */

/** @param {unknown} v @returns {Pairing | null} */
function asPairing(v) {
  const c = /** @type {any} */ (v);
  if (!c || typeof c.device !== 'string' || typeof c.code !== 'string' || !c.device || !c.code) return null;
  return { device: c.device, code: c.code, deviceId: typeof c.deviceId === 'string' && /^vx-[0-9a-f]{12}$/.test(c.deviceId) ? c.deviceId : null };
}

export class PairingStore {
  /**
   * @param {{ stateDir: string, keychain: import('../ai/credentials.js').CredentialStore | null, log: (line: string) => void }} options
   *   keychain: null = the 0600 file only
   */
  constructor({ stateDir, keychain, log }) {
    this.dir = stateDir;
    this.keychain = keychain;
    this.log = log;
    /** 'keychain' while the Keychain works; 'file' otherwise. */
    this.kind = /** @type {'keychain' | 'file'} */ (keychain ? 'keychain' : 'file');
    /** @type {Pairing | null} the Keychain pairing (keychain mode only) */
    this.cached = null;
    this.ready = this.init();
  }

  /** @param {string} name */
  file(name) {
    return path.join(this.dir, name);
  }

  /** @param {string} name @returns {unknown} */
  readJson(name) {
    try {
      return JSON.parse(fs.readFileSync(this.file(name), 'utf8'));
    } catch {
      return null;
    }
  }

  /** @param {string} name @param {unknown} value */
  writeJson(name, value) {
    fs.mkdirSync(this.dir, { recursive: true, mode: 0o700 });
    const target = this.file(name);
    const temp = `${target}.${process.pid}.tmp`;
    fs.writeFileSync(temp, JSON.stringify(value, null, 2), { mode: 0o600 });
    fs.chmodSync(temp, 0o600);
    fs.renameSync(temp, target);
  }

  /** @param {string} name */
  remove(name) {
    fs.rmSync(this.file(name), { force: true });
  }

  async init() {
    const keychain = this.keychain;
    if (!keychain) return;
    const legacy = asPairing(this.readJson('credential.json'));
    if (legacy) {
      try {
        await keychain.set(PAIRING_ACCOUNT, legacy.code); // reads the item back itself
        const back = await keychain.get(PAIRING_ACCOUNT);
        if (back !== legacy.code) throw new Error('read-back differs');
        this.writeJson('pairing.json', { device: legacy.device, deviceId: legacy.deviceId });
        this.remove('credential.json');
        this.cached = legacy;
        this.log('pairing: the remembered pairing code moved from credential.json into the macOS Keychain');
      } catch {
        this.kind = 'file';
        this.log('pairing: the macOS Keychain could not be used; the pairing code stays in credential.json (mode 0600)');
      }
      return;
    }
    const meta = /** @type {any} */ (this.readJson('pairing.json'));
    if (!meta || typeof meta.device !== 'string') return;
    try {
      const code = await keychain.get(PAIRING_ACCOUNT);
      this.cached = code ? asPairing({ device: meta.device, code, deviceId: meta.deviceId }) : null;
    } catch {
      this.log('pairing: the macOS Keychain could not be read (is it locked?); pair again in the website');
    }
  }

  /** The remembered pairing, or null. Call after `await ready`. @returns {Pairing | null} */
  current() {
    if (this.kind === 'keychain') return this.cached;
    return asPairing(this.readJson('credential.json'));
  }

  /** Where the code is kept (no secret). */
  location() {
    return this.kind === 'keychain' ? (this.keychain?.location ?? 'macOS Keychain') : this.file('credential.json');
  }

  /** @param {Pairing} pairing */
  async save(pairing) {
    await this.ready;
    const p = /** @type {Pairing} */ (asPairing(pairing));
    if (this.kind === 'keychain' && this.keychain) {
      try {
        if (this.cached?.code !== p.code) await this.keychain.set(PAIRING_ACCOUNT, p.code);
        this.writeJson('pairing.json', { device: p.device, deviceId: p.deviceId });
        this.remove('credential.json');
        this.cached = p;
        return;
      } catch {
        this.kind = 'file';
        this.log('pairing: the macOS Keychain could not be written; the pairing code is kept in credential.json (mode 0600)');
      }
    }
    this.writeJson('credential.json', p);
  }

  async clear() {
    await this.ready;
    const inKeychain = this.cached !== null || fs.existsSync(this.file('pairing.json'));
    this.cached = null;
    this.remove('credential.json');
    this.remove('pairing.json');
    if (inKeychain && this.keychain) {
      try {
        await this.keychain.clear(PAIRING_ACCOUNT);
      } catch {
        this.log('pairing: the pairing code could not be removed from the macOS Keychain');
      }
    }
  }
}
