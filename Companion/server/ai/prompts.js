// @ts-check
// Prompt Studio: the saved prompt profiles, persisted in the state folder
// as prompts.json (no secrets).
//
// Each profile says what to ask, and may override the media sent with it:
// `photos` (the latest N photos), `video` (the latest video) and `frames`
// (frames sampled from it). null means "use the global default" in
// ai-settings.json (service.js). The active profile is used by the glasses'
// encoder long press and is preselected in the website. The default profile
// becomes active when the active one is deleted. A deleted built-in prompt
// stays deleted (a tombstone in prompts.json) until it is reset. Every job
// stores a snapshot of the text it used (jobs.js), so editing a profile
// never changes history.

import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { AiError } from './errors.js';

/** The one prompt length limit (Prompt Studio, website jobs). */
export const MAX_PROMPT_TEXT = 4000;
export const MAX_PROMPT_NAME = 80;
export const MAX_PHOTOS = 6;
export const MAX_FRAMES = 12;
const MAX_PROFILES = 100;

/**
 * @typedef {{ id: string, name: string, text: string, photos: number | null, video: boolean | null,
 *   frames: number | null, builtIn: boolean, createdAt: number, updatedAt: number }} Prompt
 *   photos / video / frames: media overrides; null = the global default
 * @typedef {{ prompts: Prompt[], activeId: string, defaultId: string, deletedBuiltIns: string[] }} PromptState
 * @typedef {import('./service.js').MediaDefaults} MediaDefaults
 */

/** @type {Array<Omit<Prompt, 'builtIn' | 'createdAt' | 'updatedAt'>>} */
export const SEED_PROMPTS = [
  {
    id: 'scene',
    name: 'General Scene Description',
    text: 'Describe what is in front of me: the setting, the main objects and people, and anything that looks important or unusual. Combine what the photos and the video frames show into one short, practical description.',
    photos: null,
    video: null,
    frames: null,
  },
  {
    id: 'objects',
    name: 'Object Identification',
    text: 'Identify the main object in the photo: what it is, and what it is typically used for. If several objects are prominent, name each briefly. If you are not sure what something is, say so instead of guessing.',
    photos: null,
    video: null,
    frames: null,
  },
  {
    id: 'read-text',
    name: 'Read Text in the Image',
    text: 'Read all legible text in the photo exactly as written, in reading order (top to bottom, left to right). Do not translate or summarize. Mark words you cannot read as [illegible] and do not guess them.',
    photos: null,
    video: false,
    frames: null,
  },
  {
    id: 'product',
    name: 'Product Analysis',
    text: 'Identify the product shown: brand, product name or model, and what it is for. List the details visible on the packaging or label (size, ingredients or materials, price, warnings). Only state what is visible; say what cannot be read.',
    photos: null,
    video: null,
    frames: null,
  },
  {
    id: 'accessibility',
    name: 'Accessibility Assistant',
    text: 'I have low vision. Describe my surroundings for safe orientation, most important first: obstacles, steps, doors, signs, vehicles and people, with rough directions (left, right, ahead) and distances. Read short signs aloud. Be calm and concise.',
    photos: null,
    video: null,
    frames: null,
  },
  {
    id: 'video-summary',
    name: 'Video Scene Summary',
    text: 'Summarize what happens in the video, in time order, using the frame times. Mention who or what moves and what changes. The frames are still images; there is no sound.',
    photos: 0,
    video: true,
    frames: null,
  },
  {
    id: 'custom',
    name: 'Custom Prompt',
    text: 'Describe this photo.',
    photos: null,
    video: null,
    frames: null,
  },
];

// The media of the 1.0 seeds: a built-in still holding them is moved to the
// new overrides (Read Text: photos only; Video Scene Summary: the video
// only; the others: the default). Changed values are the user's and kept.
const SEEDS_1_0 = /** @type {Record<string, [number, boolean, number]>} */ ({
  scene: [3, true, 8],
  objects: [1, false, 8],
  'read-text': [1, false, 8],
  product: [2, false, 8],
  accessibility: [3, true, 8],
  'video-summary': [0, true, 8],
  custom: [1, false, 8],
});

const SEED_IDS = new Set(SEED_PROMPTS.map((p) => p.id));
const DEFAULT_ID = 'scene';

/** @template F @param {unknown} v @param {number} min @param {number} max @param {F} fallback @returns {number | F} */
function intIn(v, min, max, fallback) {
  return Number.isInteger(v) && /** @type {number} */ (v) >= min && /** @type {number} */ (v) <= max ? /** @type {number} */ (v) : fallback;
}

/** @param {string} message */
const bad = (message) => new AiError('AiBadRequest', 400, message);

export class PromptStore {
  /**
   * @param {{ stateDir: string, legacyPrompt?: string | null, legacyDefault?: string, now?: () => number }} options
   *   legacyPrompt: the 1.x settings.json prompt; a custom one is kept as the
   *   Custom Prompt and made active on first start.
   */
  constructor(options) {
    this.dir = options.stateDir;
    this.file = path.join(options.stateDir, 'prompts.json');
    this.now = options.now ?? Date.now;
    /** @type {PromptState} */
    this.state = this.load(options.legacyPrompt ?? null, options.legacyDefault ?? '');
  }

  /** @param {string | null} legacyPrompt @param {string} legacyDefault @returns {PromptState} */
  load(legacyPrompt, legacyDefault) {
    /** @type {any} */
    let saved = null;
    try {
      saved = JSON.parse(fs.readFileSync(this.file, 'utf8'));
    } catch {
      /* first start, or unreadable: start from the seeds */
    }
    const now = this.now();
    const v1 = saved !== null && saved.version !== 2;
    /** @type {string[]} */
    const deletedBuiltIns = Array.isArray(saved?.deletedBuiltIns) ? saved.deletedBuiltIns.filter((/** @type {unknown} */ id) => typeof id === 'string' && SEED_IDS.has(id)) : [];
    /** @type {Prompt[]} */
    const prompts = [];
    const list = Array.isArray(saved?.prompts) ? saved.prompts : [];
    for (const raw of list) {
      const p = this.sanitize(raw, now, v1);
      if (p && !prompts.some((q) => q.id === p.id)) prompts.push(p);
    }
    // Seeds missing from the file (first start, or a newer release) are
    // added, unless the user deleted them (tombstones).
    for (const seed of SEED_PROMPTS) {
      if (!prompts.some((p) => p.id === seed.id) && !deletedBuiltIns.includes(seed.id)) prompts.push({ ...seed, builtIn: true, createdAt: now, updatedAt: now });
    }
    if (prompts.length === 0) prompts.push({ ...SEED_PROMPTS[0], builtIn: true, createdAt: now, updatedAt: now });
    let activeId = typeof saved?.activeId === 'string' ? saved.activeId : DEFAULT_ID;
    let defaultId = typeof saved?.defaultId === 'string' ? saved.defaultId : DEFAULT_ID;
    if (!saved && legacyPrompt && legacyPrompt.trim() && legacyPrompt.trim() !== legacyDefault) {
      const custom = /** @type {Prompt} */ (prompts.find((p) => p.id === 'custom'));
      custom.text = legacyPrompt.trim().slice(0, MAX_PROMPT_TEXT);
      activeId = 'custom';
    }
    if (!prompts.some((p) => p.id === defaultId)) defaultId = prompts[0].id;
    if (!prompts.some((p) => p.id === activeId)) activeId = defaultId;
    const state = { prompts, activeId, defaultId, deletedBuiltIns };
    if (!saved || v1) this.write(state);
    return state;
  }

  /**
   * @param {any} raw @param {number} now @param {boolean} v1 a 1.0 file (photos/video/maxFrames always set)
   * @returns {Prompt | null}
   */
  sanitize(raw, now, v1) {
    if (!raw || typeof raw.id !== 'string' || !/^[a-z0-9_-]{1,40}$/.test(raw.id)) return null;
    if (typeof raw.name !== 'string' || !raw.name.trim() || typeof raw.text !== 'string' || !raw.text.trim()) return null;
    const builtIn = SEED_IDS.has(raw.id);
    /** @type {Pick<Prompt, 'photos' | 'video' | 'frames'>} */
    let media;
    const frames = v1 ? raw.maxFrames : raw.frames;
    if (v1 && builtIn && sameMedia(raw, SEEDS_1_0[raw.id])) {
      const seed = /** @type {(typeof SEED_PROMPTS)[number]} */ (SEED_PROMPTS.find((x) => x.id === raw.id));
      media = { photos: seed.photos, video: seed.video, frames: seed.frames };
    } else {
      media = {
        photos: raw.photos === null ? null : intIn(raw.photos, 0, MAX_PHOTOS, null),
        video: raw.video === null || typeof raw.video !== 'boolean' ? (v1 ? raw.video === true : null) : raw.video,
        frames: frames === null ? null : intIn(frames, 1, MAX_FRAMES, null),
      };
      if (media.photos === 0 && media.video === false) media.photos = null;
    }
    return {
      id: raw.id,
      name: raw.name.trim().slice(0, MAX_PROMPT_NAME),
      text: raw.text.trim().slice(0, MAX_PROMPT_TEXT),
      ...media,
      builtIn,
      createdAt: Number.isFinite(raw.createdAt) ? raw.createdAt : now,
      updatedAt: Number.isFinite(raw.updatedAt) ? raw.updatedAt : now,
    };
  }

  /** @param {PromptState} state */
  write(state) {
    fs.mkdirSync(this.dir, { recursive: true, mode: 0o700 });
    const temp = `${this.file}.${process.pid}.tmp`;
    fs.writeFileSync(temp, JSON.stringify({ version: 2, ...state }, null, 2), { mode: 0o600 });
    fs.renameSync(temp, this.file);
  }

  save() {
    this.write(this.state);
  }

  list() {
    return {
      prompts: this.state.prompts.map((p) => ({ ...p })),
      activeId: this.state.activeId,
      defaultId: this.state.defaultId,
      deletedBuiltIns: [...this.state.deletedBuiltIns],
      // Deleted built-ins by name: POST /ai/prompts/:id/reset brings one back.
      restorable: SEED_PROMPTS.filter((p) => this.state.deletedBuiltIns.includes(p.id)).map((p) => ({ id: p.id, name: p.name })),
    };
  }

  /** @param {string} id */
  get(id) {
    const p = this.state.prompts.find((q) => q.id === id);
    return p ? { ...p } : null;
  }

  active() {
    return /** @type {Prompt} */ (this.get(this.state.activeId) ?? this.get(this.state.defaultId) ?? { ...this.state.prompts[0] });
  }

  /**
   * Validates a full or partial profile.
   * @param {any} body @param {Prompt | null} base
   */
  validate(body, base) {
    const b = body ?? {};
    const name = b.name === undefined ? base?.name : b.name;
    const text = b.text === undefined ? base?.text : b.text;
    if (typeof name !== 'string' || !name.trim()) throw bad('Give the prompt a name.');
    if (name.trim().length > MAX_PROMPT_NAME) throw bad(`The name is longer than ${MAX_PROMPT_NAME} characters.`);
    if (typeof text !== 'string' || !text.trim()) throw bad('The prompt text is empty.');
    if (text.trim().length > MAX_PROMPT_TEXT) throw bad(`The prompt is longer than ${MAX_PROMPT_TEXT} characters.`);
    const photos = b.photos === undefined ? base?.photos ?? null : b.photos;
    const video = b.video === undefined ? base?.video ?? null : b.video;
    const frames = b.frames === undefined ? base?.frames ?? null : b.frames;
    if (photos !== null && (!Number.isInteger(photos) || photos < 0 || photos > MAX_PHOTOS)) throw bad(`Photos must be 0-${MAX_PHOTOS}, or null for the default.`);
    if (video !== null && typeof video !== 'boolean') throw bad('video must be true, false, or null for the default.');
    if (frames !== null && (!Number.isInteger(frames) || frames < 1 || frames > MAX_FRAMES)) throw bad(`Video frames must be 1-${MAX_FRAMES}, or null for the default.`);
    if (photos === 0 && video === false) throw bad('Include at least one photo or the latest video.');
    return { name: name.trim(), text: text.trim(), photos, video, frames };
  }

  /** @param {any} body */
  create(body) {
    if (this.state.prompts.length >= MAX_PROFILES) throw new AiError('AiBadRequest', 409, `At most ${MAX_PROFILES} prompts can be saved.`);
    const v = this.validate(body, null);
    const now = this.now();
    /** @type {Prompt} */
    const p = { id: `p${crypto.randomBytes(6).toString('hex')}`, ...v, builtIn: false, createdAt: now, updatedAt: now };
    this.state.prompts.push(p);
    this.save();
    return { ...p };
  }

  /** @param {string} id @param {any} body */
  update(id, body) {
    const p = this.state.prompts.find((q) => q.id === id);
    if (!p) throw new AiError('AiBadRequest', 404, 'No such prompt.');
    Object.assign(p, this.validate(body, p), { updatedAt: this.now() });
    this.save();
    return { ...p };
  }

  /** @param {string} id */
  duplicate(id) {
    const p = this.get(id);
    if (!p) throw new AiError('AiBadRequest', 404, 'No such prompt.');
    const name = `${p.name} (copy)`.slice(0, MAX_PROMPT_NAME);
    return this.create({ name, text: p.text, photos: p.photos, video: p.video, frames: p.frames });
  }

  /** Back to the built-in text and media; a deleted built-in comes back. @param {string} id */
  reset(id) {
    const seed = SEED_PROMPTS.find((x) => x.id === id);
    if (!seed) throw new AiError('AiBadRequest', 400, 'Only built-in prompts can be reset.');
    let p = this.state.prompts.find((q) => q.id === id);
    if (!p) {
      if (this.state.prompts.length >= MAX_PROFILES) throw new AiError('AiBadRequest', 409, `At most ${MAX_PROFILES} prompts can be saved.`);
      p = { ...seed, builtIn: true, createdAt: this.now(), updatedAt: this.now() };
      this.state.prompts.push(p);
      this.state.deletedBuiltIns = this.state.deletedBuiltIns.filter((d) => d !== id);
    }
    Object.assign(p, seed, { builtIn: true, updatedAt: this.now() });
    this.save();
    return { ...p };
  }

  /** @param {string} id */
  remove(id) {
    if (!this.state.prompts.some((q) => q.id === id)) throw new AiError('AiBadRequest', 404, 'No such prompt.');
    if (id === this.state.defaultId) throw new AiError('AiBadRequest', 409, 'The default prompt cannot be deleted. Make another prompt the default first.');
    if (this.state.prompts.length <= 1) throw new AiError('AiBadRequest', 409, 'The last prompt cannot be deleted.');
    this.state.prompts = this.state.prompts.filter((q) => q.id !== id);
    if (SEED_IDS.has(id) && !this.state.deletedBuiltIns.includes(id)) this.state.deletedBuiltIns.push(id); // stays deleted
    if (this.state.activeId === id) this.state.activeId = this.state.defaultId;
    this.save();
    return this.list();
  }

  /** @param {unknown} id */
  setActive(id) {
    if (typeof id !== 'string' || !this.get(id)) throw new AiError('AiBadRequest', 404, 'No such prompt.');
    this.state.activeId = id;
    this.save();
    return this.list();
  }

  /** @param {unknown} id */
  setDefault(id) {
    if (typeof id !== 'string' || !this.get(id)) throw new AiError('AiBadRequest', 404, 'No such prompt.');
    this.state.defaultId = id;
    this.save();
    return this.list();
  }
}

/**
 * The media a prompt uses: its overrides over the global default.
 * @param {Pick<Prompt, 'photos' | 'video' | 'frames'> | null} prompt @param {MediaDefaults} defaults
 * @returns {MediaDefaults & { source: 'profile' | 'default' }}
 */
export function effectiveMedia(prompt, defaults) {
  const o = prompt ?? { photos: null, video: null, frames: null };
  const overridden = o.photos !== null || o.video !== null || o.frames !== null;
  return {
    photos: o.photos ?? defaults.photos,
    video: o.video ?? defaults.video,
    frames: o.frames ?? defaults.frames,
    source: overridden ? 'profile' : 'default',
  };
}

/** @param {any} raw @param {[number, boolean, number] | undefined} seed */
function sameMedia(raw, seed) {
  return seed !== undefined && raw.photos === seed[0] && (raw.video === true) === seed[1] && raw.maxFrames === seed[2];
}
