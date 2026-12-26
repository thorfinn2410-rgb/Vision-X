// @ts-check
// What the gateway keeps on disk, in its state folder:
//
//   macOS    ~/Library/Application Support/VisionX Companion/
//   other    $XDG_CONFIG_HOME/visionx-companion/  (default ~/.config/...)
//   override VISIONX_STATE_DIR
//
//   credential.json  {device, code}  only while background operation is on;
//                    mode 0600 (readable by this user only). Deleted when it
//                    is turned off, on Disconnect, or when the glasses refuse
//                    the code. Plain JSON: anyone who can read your files as
//                    you can read it (as with the pairing code in the
//                    glasses' own unencrypted NVS).
//   settings.json    {autoAnswer, displayMs}  (no secrets; 1.0 also kept a
//                    `prompt`, read once to seed Prompt Studio)
//   gateway.lock     the running gateway's process id (one instance at a time)

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

/** @param {NodeJS.ProcessEnv} env */
export function defaultStateDir(env = process.env) {
  if (env.VISIONX_STATE_DIR) return path.resolve(env.VISIONX_STATE_DIR);
  if (process.platform === 'darwin') return path.join(os.homedir(), 'Library', 'Application Support', 'VisionX Companion');
  return path.join(env.XDG_CONFIG_HOME || path.join(os.homedir(), '.config'), 'visionx-companion');
}

/**
 * @typedef {{ autoAnswer: boolean, displayMs: number }} ProcessorSettings
 * @typedef {{ device: string, code: string }} Credential
 */

export const DEFAULT_PROMPT = 'Describe what is in front of me in one or two short sentences.';
export const DEFAULT_SETTINGS = /** @type {ProcessorSettings} */ ({ autoAnswer: true, displayMs: 30_000 });

export class StateStore {
  /** @param {string} dir */
  constructor(dir) {
    this.dir = dir;
  }

  ensureDir() {
    fs.mkdirSync(this.dir, { recursive: true, mode: 0o700 });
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

  /** @param {string} name @param {unknown} value @param {number} mode */
  writeJson(name, value, mode) {
    this.ensureDir();
    const target = this.file(name);
    const temp = `${target}.${process.pid}.tmp`;
    fs.writeFileSync(temp, JSON.stringify(value, null, 2), { mode });
    fs.chmodSync(temp, mode);
    fs.renameSync(temp, target);
  }

  /** @returns {Credential | null} */
  loadCredential() {
    const c = /** @type {any} */ (this.readJson('credential.json'));
    return c && typeof c.device === 'string' && typeof c.code === 'string' ? { device: c.device, code: c.code } : null;
  }

  /** @param {Credential} credential */
  saveCredential(credential) {
    this.writeJson('credential.json', credential, 0o600);
  }

  clearCredential() {
    try {
      fs.rmSync(this.file('credential.json'), { force: true });
    } catch {
      /* already gone */
    }
  }

  /** @returns {ProcessorSettings} */
  loadSettings() {
    const s = /** @type {any} */ (this.readJson('settings.json')) ?? {};
    return {
      autoAnswer: typeof s.autoAnswer === 'boolean' ? s.autoAnswer : DEFAULT_SETTINGS.autoAnswer,
      displayMs: Number.isInteger(s.displayMs) && s.displayMs >= 0 && s.displayMs <= 600_000 ? s.displayMs : DEFAULT_SETTINGS.displayMs,
    };
  }

  /** The 1.0 settings.json prompt (seeds Prompt Studio's Custom Prompt once), or null. */
  legacyPrompt() {
    const s = /** @type {any} */ (this.readJson('settings.json')) ?? {};
    return typeof s.prompt === 'string' && s.prompt.trim() ? s.prompt.trim() : null;
  }

  /** @param {ProcessorSettings} settings */
  saveSettings(settings) {
    this.writeJson('settings.json', settings, 0o600);
  }

  /**
   * Takes the single-instance lock. Returns the other instance's pid when one
   * is running, or null when this process now holds the lock.
   * @returns {number | null}
   */
  acquireLock() {
    this.ensureDir();
    const lock = this.file('gateway.lock');
    for (let attempt = 0; attempt < 2; attempt++) {
      try {
        fs.writeFileSync(lock, String(process.pid), { flag: 'wx', mode: 0o600 });
        return null;
      } catch {
        const pid = Number.parseInt(fs.readFileSync(lock, 'utf8'), 10);
        if (Number.isInteger(pid) && pid > 0 && pid !== process.pid && isAlive(pid)) return pid;
        fs.rmSync(lock, { force: true }); // stale: the old process is gone
      }
    }
    return null;
  }

  releaseLock() {
    try {
      const lock = this.file('gateway.lock');
      if (fs.readFileSync(lock, 'utf8').trim() === String(process.pid)) fs.rmSync(lock, { force: true });
    } catch {
      /* not ours or gone */
    }
  }
}

/** @param {number} pid */
function isAlive(pid) {
  try {
    process.kill(pid, 0);
    return true;
  } catch (err) {
    return /** @type {{ code?: string }} */ (err).code === 'EPERM';
  }
}
