// @ts-check
// The manual media selection (selection.json in the state folder): up to 16
// library keys chosen in the website. When it is not empty, the next AI job
// (from the glasses or the website) uses exactly these items instead of the
// prompt's or the default media, and the selection is cleared: one use.

import fs from 'node:fs';
import path from 'node:path';
import { AiError } from './errors.js';

export const MAX_SELECTION = 16;

export class SelectionStore {
  /** @param {{ stateDir: string, exists: (key: string) => boolean, now?: () => number }} options */
  constructor(options) {
    this.dir = options.stateDir;
    this.file = path.join(options.stateDir, 'selection.json');
    this.exists = options.exists;
    this.now = options.now ?? Date.now;
    /** @type {{ keys: string[], setAt: number | null }} */
    this.state = { keys: [], setAt: null };
    try {
      const saved = JSON.parse(fs.readFileSync(this.file, 'utf8'));
      if (Array.isArray(saved?.keys)) {
        this.state = { keys: saved.keys.filter((/** @type {unknown} */ k) => typeof k === 'string').slice(0, MAX_SELECTION), setAt: Number.isFinite(saved.setAt) ? saved.setAt : null };
      }
    } catch {
      /* none */
    }
  }

  get() {
    return { keys: [...this.state.keys], setAt: this.state.setAt, max: MAX_SELECTION };
  }

  /** @param {unknown} keys */
  set(keys) {
    if (!Array.isArray(keys) || keys.length > MAX_SELECTION || !keys.every((k) => typeof k === 'string' && k.length > 0 && k.length <= 300)) {
      throw new AiError('AiBadRequest', 400, `keys must list 0-${MAX_SELECTION} library items.`);
    }
    const unique = [...new Set(/** @type {string[]} */ (keys))];
    const missing = unique.filter((k) => !this.exists(k));
    if (missing.length) throw new AiError('AiBadRequest', 404, `${missing.length} selected item(s) are not in the library.`);
    this.state = { keys: unique, setAt: unique.length ? this.now() : null };
    this.save();
    return this.get();
  }

  clear() {
    this.state = { keys: [], setAt: null };
    this.save();
    return this.get();
  }

  /** The selection for one job, cleared at once (one use); null when empty. */
  take() {
    if (this.state.keys.length === 0) return null;
    const keys = [...this.state.keys];
    this.clear();
    return keys;
  }

  save() {
    fs.mkdirSync(this.dir, { recursive: true, mode: 0o700 });
    const temp = `${this.file}.${process.pid}.tmp`;
    fs.writeFileSync(temp, JSON.stringify({ version: 1, ...this.state }), { mode: 0o600 });
    fs.renameSync(temp, this.file);
  }
}
