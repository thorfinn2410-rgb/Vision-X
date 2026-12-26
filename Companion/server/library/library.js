// @ts-check
// The Mac media library: a second copy of the glasses' photos and videos.
//
// The microSD card stays the authoritative copy. Nothing here deletes or
// changes anything on the card. The library folder (VISIONX_LIBRARY_DIR,
// default <state folder>/Media) holds:
//   photos/<glasses>/IMG_nnnnnn.jpg   <glasses>: the deviceId (protocol v2) or the address (v1)
//   videos/<glasses>/VID_nnnnnn.avi
//   posters/<hash>.jpg                the first valid frame of each video (a cache)
//   thumbs/<hash>.jpg                 photo thumbnails for the website's grid (a cache)
//   library.json                      the index and the transfer queue (no secrets)
//   library.json.bak                  the index as it was before the v2 migration
//
// Identity.
// - Protocol v2 glasses (firmware 1.5.0, GET /api/info apiVersion 2): an
//   original is `deviceId~cardId~kind~id`. IDs are never reused on a card,
//   so the key survives address changes (IP <-> visionx.local), reconnects
//   and gateway restarts.
// - v1 glasses (reduced mode, with a warning): `<address>~kind~name~size`,
//   as in 1.0.
// - Migration: the first v2 listing of a file adopts a v1 entry with the same
//   kind, name and size: the key changes in place, the stored file path stays
//   (no file is moved, downloaded again or deleted), and the old key keeps
//   working as an alias. library.json is copied to library.json.bak first.
//
// Discovery.
// - v2: `GET /api/photos?after=<highest id seen>` (oldest first) after every
//   (re)connect and every 60 s while live, plus a full listing at the first
//   connect after a start and every 10 min.
// - v1: the newest-first listing of 1.0.
// - CAPTURE_COMPLETE and VIDEO_COMPLETE queue the new file at once.
//
// Transfer queue (persisted in library.json, survives restarts).
// - States: pending -> downloading -> verifying -> synced, or failed;
//   removed is a tombstone (Mac copy deleted on purpose; not downloaded
//   again until a retry).
// - Each entry keeps attempts, nextRetryAt and the bytes of its .part file.
// - Exactly one transfer at a time (the glasses have one request slot).
// - Paused while the glasses record (VIDEO_STARTED .. VIDEO_COMPLETE, or the
//   status cache): a running transfer is stopped and resumed afterwards.
// - Retry: failures back off (5 s, 30 s, 2 min, 10 min, 30 min); after 5
//   the entry is failed until the next reconnect or a manual retry.
//
// Download and verification.
// - Streamed to `.<hash>.part` next to the final file, never held in memory.
// - v2: a failed transfer keeps its .part; the next attempt sends
//   `Range: bytes=<part length>-` and appends only to a 206 whose
//   Content-Range starts at the part length and has the listed total.
//   Anything else (200, 416, another range) restarts from 0.
// - Content-Length is not used. The file must have exactly the listed size;
//   then CRC-32 over [crcOffset, end) must equal the listed crc32 (v2, when
//   present); then JPEG SOI/EOI or the AVI structure. A CRC mismatch
//   discards the .part and retries with back-off.
// - Structure. With a matching CRC-32 the bytes are proven identical to the
//   card's original, so a structure problem is the card file's own: the
//   copy is committed (a faithful second copy) with `integrity: 'damaged'`
//   and `damagedReason` (e.g. NoJpegEoi, TooFewValidFrames), so AI jobs can
//   skip it. Without a CRC (v1, or none listed) a transfer error cannot be
//   told from a damaged card file: the .part is discarded and the download
//   retried from 0, up to STRUCTURE_ATTEMPTS times, then the entry fails.
// - Commit: fsync, then a hard link to a free name (never replaces an
//   existing file, so a verified original is never overwritten), then the
//   index is written atomically, and only then is the item reported synced.
// - Space: a download needs its size plus minFreeBytes free on the Mac.
// - Delete removes only the Mac copy and leaves a tombstone.

import crypto from 'node:crypto';
import { EventEmitter } from 'node:events';
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { AviError, MAX_AVI_BYTES, readAviFile, withAviSlot } from '../media/avi.js';
import { defaultThumbnailer, jpegSize, THUMB_EDGE_PX, withThumbSlot } from '../media/thumbnail.js';

// Firmware list limits (HttpApi.cpp kMaxListLimit, kMaxVideoLimit).
const PAGE = { photo: 50, video: 20 };
const BACKOFF_MS = [5_000, 30_000, 120_000, 600_000, 1_800_000];
const MAX_ATTEMPTS = BACKOFF_MS.length;
const STRUCTURE_ATTEMPTS = 3; // structure-only verification (no CRC): tries before the entry fails
const RECONCILE_MS = 60_000;
const FULL_RECONCILE_MS = 600_000;
// Right after a boot the glasses answer before their first status snapshot:
// cardId and bootId are null then (docs/PROTOCOL.md section 3). Listing in that
// window would key the files under "nocard", so the listing waits this long.
const STARTING_RETRY_MS = 2_000;
const IDLE_TIMEOUT_MS = 20_000; // no bytes for this long: the transfer is cut off
const QUEUE_SHOWN = 10;
const SAVE_PROGRESS_BYTES = 256 * 1024;
export const MAX_PHOTO_BYTES = 8 * 1024 * 1024;
export const MAX_VIDEO_BYTES = MAX_AVI_BYTES;

/**
 * @typedef {'photo' | 'video'} MediaKind
 * @typedef {'pending' | 'downloading' | 'verifying' | 'synced' | 'failed' | 'removed'} ItemStatus
 * @typedef {{ durationMs: number, frames: number, width: number, height: number }} VideoMeta
 * @typedef {'ok' | 'damaged'} Integrity
 *   null: not copied yet, or copied by 1.0 (checked by 1.0's own rules)
 * @typedef {{ reason: string, detail: string }} StructureProblem
 * @typedef {{
 *   key: string, kind: MediaKind, device: string, deviceId: number, name: string, sizeBytes: number,
 *   status: ItemStatus, firstSeenAt: number, syncedAt: number | null, sha256: string | null,
 *   attempts: number, error: string | null, video: VideoMeta | null,
 *   glassesId: string | null, cardId: string | null,
 *   crc32: string | null, crcOffset: number | null, capturedAt: number | null, timeValid: boolean | null,
 *   nextRetryAt: number | null, partBytes: number, legacyKey: string | null,
 *   integrity: Integrity | null, damagedReason: string | null, damagedDetail: string | null,
 *   file: string | null, part: string | null, permanent?: boolean,
 * }} StoredItem
 *   deviceId: the file's number on the card (IMG_nnnnnn); glassesId: the glasses' deviceId (vx-…, v2)
 * @typedef {Omit<StoredItem, 'file' | 'part' | 'permanent'>} Item
 * @typedef {{ id: number, name: string, sizeBytes: number, width?: number, height?: number, frames?: number, durationMs?: number,
 *   crc32?: string | null, crcOffset?: number | null, capturedAt?: number | null, timeValid?: boolean }} ListedFile
 * @typedef {{ label: string, v2: boolean, glassesId: string | null, cardId: string | null }} Identity
 */

export class LibraryError extends Error {
  /** @param {string} code @param {number} status @param {string} message */
  constructor(code, status, message) {
    super(message);
    this.code = code;
    this.status = status;
  }
}

/**
 * The structure check of a media file on disk: JPEG start and end markers, or
 * the AVI structure (with the video's size and length). `problem` is null when
 * the file is sound. Also used by scripts/hw-acceptance.mjs.
 * @param {MediaKind} kind @param {string} file @param {number} size
 * @returns {Promise<{ problem: StructureProblem | null, video: { durationMs: number, frames: number, width: number, height: number } | null }>}
 */
export async function checkFileStructure(kind, file, size) {
  if (kind === 'photo') {
    const fh = await fs.promises.open(file, 'r');
    try {
      const head = Buffer.alloc(Math.min(2, size));
      const tail = Buffer.alloc(Math.min(16, size));
      await fh.read(head, 0, head.length, 0);
      await fh.read(tail, 0, tail.length, size - tail.length);
      if (!(head[0] === 0xff && head[1] === 0xd8)) return { problem: { reason: 'NotJpeg', detail: 'The file is not a JPEG (no start marker).' }, video: null };
      if (!tail.includes(Buffer.from([0xff, 0xd9]))) return { problem: { reason: 'NoJpegEoi', detail: 'The JPEG is incomplete (no end marker).' }, video: null };
      return { problem: null, video: null };
    } finally {
      await fh.close();
    }
  }
  try {
    const { video: v } = await withAviSlot(() => readAviFile(file));
    return { problem: null, video: { durationMs: Math.round((v.totalFrames * v.microsPerFrame) / 1000), frames: v.totalFrames, width: v.width, height: v.height } };
  } catch (err) {
    if (err instanceof AviError) return { problem: { reason: err.code, detail: err.message }, video: null };
    throw err;
  }
}

/** @param {string} label */
export function deviceSlug(label) {
  return label.toLowerCase().replace(/[^a-z0-9.-]+/g, '-').replace(/^-+|-+$/g, '').slice(0, 63) || 'device';
}

const NAME = { photo: /^IMG_\d{6}\.jpg$/, video: /^VID_\d{6}\.avi$/ };
const CRC = /^[0-9a-f]{8}$/;

/** @param {StoredItem} s @returns {Item} */
function publicItem(s) {
  const { file: _f, part: _p, permanent: _x, ...item } = s;
  return item;
}

/** @param {string} key */
const hashOf = (key) => crypto.createHash('sha1').update(key).digest('hex').slice(0, 24);

export class MediaLibrary extends EventEmitter {
  /**
   * @param {{
   *   root: string,
   *   session: import('../device/session.js').DeviceSession,
   *   log: (line: string) => void,
   *   minFreeBytes?: number,
   *   now?: () => number,
   *   freeBytes?: (dir: string) => number | null,
   *   autoStart?: boolean,
   *   backoffMs?: number[],
   *   reconcileMs?: number,
   *   startingRetryMs?: number,
   *   fullReconcileMs?: number,
   *   thumbnailer?: import('../media/thumbnail.js').Thumbnailer | null,
   * }} options
   */
  constructor(options) {
    super();
    this.root = options.root;
    this.session = options.session;
    this.log = options.log;
    this.minFreeBytes = options.minFreeBytes ?? 500 * 1024 * 1024;
    this.now = options.now ?? Date.now;
    this.freeBytesOf = options.freeBytes ?? defaultFreeBytes;
    this.backoff = options.backoffMs ?? BACKOFF_MS;
    this.fullReconcileMs = options.fullReconcileMs ?? FULL_RECONCILE_MS;
    this.startingRetryMs = options.startingRetryMs ?? STARTING_RETRY_MS;
    /** @type {ReturnType<typeof setTimeout> | null} */
    this.startingTimer = null;
    this.thumbnailer = options.thumbnailer === undefined ? defaultThumbnailer() : options.thumbnailer;
    this.indexFile = path.join(this.root, 'library.json');
    /** @type {Map<string, StoredItem>} */
    this.items = new Map();
    /** @type {Map<string, string>} v1 key -> v2 key (migrated entries) */
    this.aliases = new Map();
    /** @type {Set<string>} v1 devices whose card was listed completely at least once */
    this.fullyListed = new Set();
    /** @type {Record<string, { photo: number, video: number }>} v2: highest id listed per glasses~card */
    this.cursors = {};
    /** @type {Map<string, number>} v2: last complete listing per glasses~card (this run) */
    this.lastFullAt = new Map();
    /** @type {string[]} keys asked for by a job: downloaded first */
    this.priority = [];
    /** @type {StoredItem | null} */
    this.active = null;
    /** @type {{ key: string, name: string, kind: MediaKind, bytes: number, totalBytes: number, resumedFrom: number, startedAt: number, controller: AbortController } | null} */
    this.transfer = null;
    this.listing = false;
    /** @type {Promise<any> | null} */
    this.listingPromise = null;
    /** @type {number | null} the last card listing */
    this.lastSyncAt = null;
    /** @type {number | null} the last file copied and verified */
    this.lastSuccessAt = null;
    /** @type {string | null} */
    this.lastError = null;
    this.lowSpace = false;
    /** @type {NodeJS.Timeout | null} */
    this.timer = null;
    /** @type {NodeJS.Timeout | null} */
    this.wakeTimer = null;
    this.saveScheduled = false;
    this.writeVersion = 0;
    this.tempSeq = 0;
    this.backedUp = false;
    this.stopped = false;
    this.load();

    this.onEvent = (/** @type {any} */ event) => this.handleEvent(event);
    this.onLive = () => {
      this.reviveFailed();
      void this.reconcile();
    };
    this.onCard = () => void this.reconcile({ fresh: true });
    this.onRecording = (/** @type {boolean} */ on) => {
      if (on) this.transfer?.controller.abort('paused');
      else this.kick();
    };
    this.session.on('event', this.onEvent);
    this.session.on('live', this.onLive);
    this.session.on('recording', this.onRecording);
    this.session.on('card', this.onCard);
    if (options.autoStart !== false) {
      this.timer = setInterval(() => {
        if (this.session.state === 'live') void this.reconcile();
      }, options.reconcileMs ?? RECONCILE_MS);
      this.timer.unref?.();
    }
  }

  stop() {
    this.stopped = true;
    if (this.timer) clearInterval(this.timer);
    if (this.wakeTimer) clearTimeout(this.wakeTimer);
    if (this.startingTimer) clearTimeout(this.startingTimer);
    this.transfer?.controller.abort('stopped');
    this.session.off('event', this.onEvent);
    this.session.off('live', this.onLive);
    this.session.off('recording', this.onRecording);
    this.session.off('card', this.onCard);
    this.flush();
  }

  // ---- index ---------------------------------------------------------------

  load() {
    fs.mkdirSync(this.root, { recursive: true, mode: 0o700 });
    /** @type {any} */
    let saved = null;
    try {
      saved = JSON.parse(fs.readFileSync(this.indexFile, 'utf8'));
    } catch {
      /* first start */
    }
    // An index from 1.0 (version 1) is kept as it was before anything rewrites it.
    if (saved && saved.version !== 2) this.backupIndex();
    for (const raw of Object.values(saved?.items ?? {})) {
      const s = /** @type {StoredItem} */ (raw);
      if (!s || typeof s.key !== 'string' || (s.kind !== 'photo' && s.kind !== 'video')) continue;
      s.glassesId = typeof s.glassesId === 'string' ? s.glassesId : null;
      s.cardId = typeof s.cardId === 'string' ? s.cardId : null;
      s.crc32 = typeof s.crc32 === 'string' && CRC.test(s.crc32) ? s.crc32 : null;
      s.crcOffset = Number.isInteger(s.crcOffset) ? s.crcOffset : null;
      s.capturedAt = typeof s.capturedAt === 'number' ? s.capturedAt : null;
      s.timeValid = typeof s.timeValid === 'boolean' ? s.timeValid : null;
      s.legacyKey = typeof s.legacyKey === 'string' ? s.legacyKey : null;
      s.nextRetryAt = typeof s.nextRetryAt === 'number' ? s.nextRetryAt : null;
      s.integrity = s.integrity === 'ok' || s.integrity === 'damaged' ? s.integrity : null;
      s.damagedReason = s.integrity === 'damaged' && typeof s.damagedReason === 'string' ? s.damagedReason : null;
      s.damagedDetail = s.integrity === 'damaged' && typeof s.damagedDetail === 'string' ? s.damagedDetail : null;
      delete (/** @type {any} */ (s).nextAttemptAt); // 1.0 field
      if (s.status === 'downloading' || s.status === 'verifying') s.status = 'pending'; // interrupted by a restart
      if (s.status === 'synced' && (!s.file || !fs.existsSync(path.join(this.root, s.file)))) {
        // The file was removed outside the website: keep the tombstone.
        s.status = 'removed';
        s.file = null;
        s.error = 'The Mac copy was deleted outside the website.';
      }
      s.part = typeof s.part === 'string' && s.status === 'pending' ? s.part : null;
      s.partBytes = s.part ? sizeSync(path.join(this.root, s.part)) : 0;
      if (s.part && s.partBytes === 0) s.part = null;
      this.items.set(s.key, s);
      if (s.legacyKey) this.aliases.set(s.legacyKey, s.key);
    }
    for (const d of Array.isArray(saved?.fullyListed) ? saved.fullyListed : []) if (typeof d === 'string') this.fullyListed.add(d);
    for (const k of Array.isArray(saved?.priority) ? saved.priority : []) if (typeof k === 'string' && this.items.has(k)) this.priority.push(k);
    if (saved?.cursors && typeof saved.cursors === 'object') {
      for (const [scope, c] of Object.entries(saved.cursors)) {
        const v = /** @type {any} */ (c);
        if (Number.isInteger(v?.photo) && Number.isInteger(v?.video)) this.cursors[scope] = { photo: v.photo, video: v.video };
      }
    }
    if (typeof saved?.lastSyncAt === 'number') this.lastSyncAt = saved.lastSyncAt;
    if (typeof saved?.lastSuccessAt === 'number') this.lastSuccessAt = saved.lastSuccessAt;
    const parts = new Set([...this.items.values()].map((s) => s.part && path.join(this.root, s.part)).filter(Boolean));
    this.removeStaleParts(this.root, parts);
  }

  /** Removes .part files no queue entry refers to (incomplete downloads, never media). @param {string} dir @param {Set<string | null>} keep */
  removeStaleParts(dir, keep) {
    let entries;
    try {
      entries = fs.readdirSync(dir, { withFileTypes: true });
    } catch {
      return;
    }
    for (const e of entries) {
      const p = path.join(dir, e.name);
      if (e.isDirectory()) this.removeStaleParts(p, keep);
      else if (e.name.endsWith('.part') && !keep.has(p)) fs.rmSync(p, { force: true });
    }
  }

  /** Copies library.json once before it is rewritten in the new format (never overwrites a backup). */
  backupIndex() {
    if (this.backedUp || !fs.existsSync(this.indexFile)) return;
    const first = `${this.indexFile}.bak`;
    const target = fs.existsSync(first) ? `${this.indexFile}.${this.now()}.bak` : first;
    try {
      fs.copyFileSync(this.indexFile, target, fs.constants.COPYFILE_EXCL);
      fs.chmodSync(target, 0o600);
      this.backedUp = true;
      this.log(`library: index backed up to ${path.basename(target)} before the update`);
    } catch (err) {
      this.log(`library: index backup failed (${err instanceof Error ? err.message : 'error'})`);
    }
  }

  /** @param {StoredItem} [override] an item's next state, written before it is shown */
  snapshot(override) {
    const items = Object.fromEntries(this.items);
    if (override) items[override.key] = override;
    return {
      version: 2,
      lastSyncAt: this.lastSyncAt,
      lastSuccessAt: this.lastSuccessAt,
      fullyListed: [...this.fullyListed],
      cursors: this.cursors,
      priority: this.priority,
      items,
    };
  }

  scheduleSave() {
    if (this.saveScheduled) return;
    this.saveScheduled = true;
    setTimeout(() => {
      this.saveScheduled = false;
      if (!this.stopped) this.flush();
    }, 250).unref?.();
  }

  /** Writes the index now (synchronous: used on stop and by the debounced save). */
  flush() {
    this.writeVersion += 1;
    const temp = `${this.indexFile}.${process.pid}.${++this.tempSeq}.tmp`;
    try {
      fs.mkdirSync(this.root, { recursive: true, mode: 0o700 });
      fs.writeFileSync(temp, JSON.stringify(this.snapshot()), { mode: 0o600 });
      fs.renameSync(temp, this.indexFile);
    } catch (err) {
      fs.rmSync(temp, { force: true });
      this.log(`library: index not saved (${err instanceof Error ? err.message : 'error'})`);
    }
  }

  /**
   * Writes the index atomically and durably (temp file, fsync, rename). A newer write wins.
   * @param {StoredItem} [override] @returns {Promise<boolean>} false when not written (overtaken or failed)
   */
  async persist(override) {
    const version = ++this.writeVersion;
    const data = JSON.stringify(this.snapshot(override));
    const temp = `${this.indexFile}.${process.pid}.${++this.tempSeq}.tmp`;
    try {
      const fh = await fs.promises.open(temp, 'w', 0o600);
      try {
        await fh.writeFile(data);
        await fh.sync();
      } finally {
        await fh.close();
      }
      if (version !== this.writeVersion) {
        await fs.promises.rm(temp, { force: true });
        return false;
      }
      await fs.promises.rename(temp, this.indexFile);
      return true;
    } catch (err) {
      await fs.promises.rm(temp, { force: true }).catch(() => {});
      this.log(`library: index not saved (${err instanceof Error ? err.message : 'error'})`);
      return false;
    }
  }

  // ---- identity -------------------------------------------------------------

  /** The connected glasses as the library sees them, or null. @returns {Identity | null} */
  identity() {
    const label = this.session.deviceLabel();
    if (!label) return null;
    const info = this.session.gateway.info;
    const v2 = info?.mode === 'v2' && typeof info.deviceId === 'string';
    return { label, v2, glassesId: v2 ? /** @type {string} */ (info?.deviceId) : null, cardId: v2 ? (info?.cardId ?? null) : null };
  }

  /** Whether an entry is a file of the connected glasses' inserted card. @param {StoredItem} s @param {Identity} id */
  static belongs(s, id) {
    return id.v2 ? s.glassesId === id.glassesId && s.cardId === id.cardId : s.glassesId === null && s.device === id.label;
  }

  /** @param {Identity} id @param {MediaKind} kind @param {ListedFile} f */
  static keyOf(id, kind, f) {
    return id.v2 ? `${id.glassesId}~${id.cardId ?? 'nocard'}~${kind}~${f.id}` : `${deviceSlug(id.label)}~${kind}~${f.name}~${f.sizeBytes}`;
  }

  /** @param {string} key */
  resolve(key) {
    return this.items.has(key) ? key : (this.aliases.get(key) ?? key);
  }

  // ---- queries -------------------------------------------------------------

  /** @param {string} key */
  get(key) {
    const s = this.items.get(this.resolve(key));
    return s ? publicItem(s) : null;
  }

  /** Absolute path of a synced item's file, or null. @param {string} key */
  filePath(key) {
    const s = this.items.get(this.resolve(key));
    if (!s || s.status !== 'synced' || !s.file) return null;
    return path.join(this.root, s.file);
  }

  /** Newest first: by the card's sequence within one card, then capture time, then first-seen time. @param {StoredItem} a @param {StoredItem} b */
  static compare(a, b) {
    const sameCard = a.kind === b.kind && (a.glassesId ? a.glassesId === b.glassesId && a.cardId === b.cardId : !b.glassesId && a.device === b.device);
    if (sameCard && a.deviceId !== b.deviceId) return b.deviceId - a.deviceId;
    if (a.capturedAt && b.capturedAt && a.capturedAt !== b.capturedAt) return b.capturedAt - a.capturedAt;
    if (a.firstSeenAt !== b.firstSeenAt) return b.firstSeenAt - a.firstSeenAt;
    return a.key < b.key ? 1 : -1;
  }

  /**
   * @param {{ kind?: string, status?: string, integrity?: string, q?: string, before?: string, limit?: number, order?: 'newest' | 'oldest' }} query
   */
  list(query = {}) {
    const limit = Math.max(1, Math.min(200, Math.trunc(query.limit ?? 60) || 60));
    const q = (query.q ?? '').trim().toLowerCase();
    let all = [...this.items.values()].filter(
      (s) =>
        (!query.kind || s.kind === query.kind) &&
        (!query.status || s.status === query.status) &&
        (!query.integrity || s.integrity === query.integrity) &&
        (!q || s.name.toLowerCase().includes(q) || s.device.includes(q) || (s.glassesId ?? '').includes(q)),
    );
    all.sort(query.order === 'oldest' ? (a, b) => MediaLibrary.compare(b, a) : MediaLibrary.compare);
    if (query.before) {
      const before = this.resolve(query.before);
      const at = all.findIndex((s) => s.key === before);
      all = at >= 0 ? all.slice(at + 1) : [];
    }
    const page = all.slice(0, limit);
    return { items: page.map(publicItem), nextCursor: all.length > limit ? page[page.length - 1].key : null };
  }

  /**
   * The newest synced items of a kind from the connected glasses (any card),
   * or from every device when none is connected.
   * @param {MediaKind} kind @param {number} count
   */
  latest(kind, count, { skipDamaged = false } = {}) {
    const id = this.identity();
    const mine = (/** @type {StoredItem} */ s) =>
      !id || (id.v2 ? s.glassesId === id.glassesId || (s.glassesId === null && s.device === id.label) : s.glassesId === null && s.device === id.label);
    return [...this.items.values()]
      .filter((s) => s.kind === kind && s.status === 'synced' && mine(s) && !(skipDamaged && s.integrity === 'damaged'))
      .sort(MediaLibrary.compare)
      .slice(0, Math.max(0, count))
      .map(publicItem);
  }

  /** Why downloads are not running, or null. */
  pauseReason() {
    if (this.lowSpace) return 'lowSpace';
    if (this.session.wrongDevice) return 'wrongDevice';
    if (!this.identity() || !this.session.hasCode()) return 'notConnected';
    if (this.session.recording) return 'recording';
    return null;
  }

  status() {
    let photos = 0;
    let videos = 0;
    const q = { pending: 0, downloading: 0, verifying: 0, failed: 0 };
    let removed = 0;
    let damaged = 0;
    for (const s of this.items.values()) {
      if (s.status === 'synced' && s.integrity === 'damaged') damaged++;
      if (s.status === 'synced') s.kind === 'photo' ? photos++ : videos++;
      else if (s.status === 'removed') removed++;
      else q[s.status]++;
    }
    const now = this.now();
    const rank = (/** @type {StoredItem} */ s) => (s === this.active ? 0 : this.priority.includes(s.key) ? 1 : s.status === 'failed' ? 3 : 2);
    const queued = [...this.items.values()]
      .filter((s) => s.status !== 'synced' && s.status !== 'removed')
      .sort((a, b) => rank(a) - rank(b) || (a.nextRetryAt ?? 0) - (b.nextRetryAt ?? 0) || MediaLibrary.compare(b, a))
      .slice(0, QUEUE_SHOWN)
      .map((s) => ({
        key: s.key,
        kind: s.kind,
        name: s.name,
        state: s.status,
        attempts: s.attempts,
        nextRetryAt: s.status === 'pending' && s.nextRetryAt !== null && s.nextRetryAt > now ? s.nextRetryAt : null,
        partBytes: s.partBytes,
        sizeBytes: s.sizeBytes,
        error: s.error,
      }));
    const id = this.identity();
    const t = this.transfer;
    const pending = q.pending + q.downloading + q.verifying;
    return {
      root: this.root,
      photos,
      videos,
      pending,
      failed: q.failed,
      removed,
      damaged,
      syncing: this.active !== null || this.listing,
      active: this.active ? publicItem(this.active) : null,
      waiting: Math.max(0, pending - (this.active ? 1 : 0)),
      lastSyncAt: this.lastSyncAt,
      lastSuccessAt: this.lastSuccessAt,
      lastError: this.lastError,
      freeBytes: this.freeBytesOf(this.root),
      minFreeBytes: this.minFreeBytes,
      lowSpace: this.lowSpace,
      mode: id ? (id.v2 ? 'v2' : 'v1') : null,
      warning: id ? (this.session.gateway.info?.warning ?? null) : null,
      paused: this.pauseReason(),
      queue: { ...q, total: pending + q.failed },
      queueItems: queued,
      transfer: t
        ? { key: t.key, name: t.name, kind: t.kind, state: this.active?.status ?? 'downloading', bytes: t.bytes, totalBytes: t.totalBytes, resumedFrom: t.resumedFrom, startedAt: t.startedAt }
        : null,
    };
  }

  // ---- changes from the website ---------------------------------------------

  /** Removes the Mac copy only (the card keeps the original). @param {string} key */
  removeLocal(key) {
    const s = this.items.get(this.resolve(key));
    if (!s) throw new LibraryError('NotFound', 404, 'No such item in the library.');
    if (s.status === 'downloading' || s.status === 'verifying') throw new LibraryError('Busy', 409, 'The file is being downloaded right now. Try again in a moment.');
    if (s.file) fs.rmSync(path.join(this.root, s.file), { force: true });
    if (s.part) fs.rmSync(path.join(this.root, s.part), { force: true });
    fs.rmSync(this.posterPath(s), { force: true });
    fs.rmSync(this.thumbPath(s), { force: true });
    s.file = null;
    s.part = null;
    s.partBytes = 0;
    s.status = 'removed';
    s.syncedAt = null;
    s.error = null;
    s.nextRetryAt = null;
    this.priority = this.priority.filter((k) => k !== s.key);
    this.log(`library: Mac copy of ${s.name} removed (the microSD original is kept)`);
    this.scheduleSave();
    this.emit('changed', publicItem(s));
    return publicItem(s);
  }

  /** @param {string} key */
  retry(key) {
    const s = this.items.get(this.resolve(key));
    if (!s) throw new LibraryError('NotFound', 404, 'No such item in the library.');
    if (s.status === 'synced' || s.status === 'downloading' || s.status === 'verifying') return publicItem(s);
    s.status = 'pending';
    s.attempts = 0;
    s.permanent = false;
    s.nextRetryAt = null;
    this.scheduleSave();
    this.kick();
    return publicItem(s);
  }

  /** After a (re)connect: failed entries get new attempts, waiting ones go now. */
  reviveFailed() {
    for (const s of this.items.values()) {
      if (s.status === 'failed' && !s.permanent) {
        s.status = 'pending';
        s.attempts = 0;
        s.nextRetryAt = null;
      } else if (s.status === 'pending') {
        s.nextRetryAt = null;
      }
    }
  }

  // ---- device events and listing ---------------------------------------------

  /** @param {any} event */
  handleEvent(event) {
    const id = this.identity();
    if (!id || !event) return;
    if (event.event === 'CAPTURE_COMPLETE' && event.photo) {
      if (this.upsert(id, 'photo', event.photo)) this.kick();
    } else if (event.event === 'VIDEO_COMPLETE' && event.video) {
      if (this.upsert(id, 'video', event.video)) this.kick();
    }
  }

  /**
   * Adds a file seen on the card (or refreshes its details).
   * @param {Identity} id @param {MediaKind} kind @param {ListedFile} f
   * @returns {StoredItem | null}
   */
  upsert(id, kind, f) {
    if (!Number.isInteger(f?.id) || f.id < 1 || typeof f.name !== 'string' || !NAME[kind].test(f.name)) return null;
    if (!Number.isInteger(f.sizeBytes) || f.sizeBytes <= 0) return null;
    const key = MediaLibrary.keyOf(id, kind, f);
    let s = this.items.get(key) ?? (id.v2 ? this.migrate(id, kind, f, key) : null);
    if (!s) {
      s = {
        key,
        kind,
        device: id.label,
        deviceId: f.id,
        name: f.name,
        sizeBytes: f.sizeBytes,
        status: 'pending',
        firstSeenAt: this.now(),
        syncedAt: null,
        sha256: null,
        attempts: 0,
        error: null,
        video: null,
        glassesId: id.glassesId,
        cardId: id.v2 ? (id.cardId ?? null) : null,
        crc32: null,
        crcOffset: null,
        capturedAt: null,
        timeValid: null,
        nextRetryAt: null,
        partBytes: 0,
        legacyKey: null,
        integrity: null,
        damagedReason: null,
        damagedDetail: null,
        file: null,
        part: null,
      };
      this.items.set(key, s);
      this.scheduleSave();
    } else if (id.v2 && s.sizeBytes !== f.sizeBytes) {
      if (s.status === 'synced' || s.status === 'removed') return s; // keep the verified copy as it is
      // Not copied yet and the card's file changed: start over.
      this.dropPart(s);
      s.sizeBytes = f.sizeBytes;
      s.name = f.name;
    }
    if (id.v2 && s.status !== 'synced') {
      if (typeof f.crc32 === 'string' && CRC.test(f.crc32) && Number.isInteger(f.crcOffset)) {
        s.crc32 = f.crc32;
        s.crcOffset = /** @type {number} */ (f.crcOffset);
      }
      if (typeof f.capturedAt === 'number') s.capturedAt = f.capturedAt;
      if (typeof f.timeValid === 'boolean') s.timeValid = f.timeValid;
    }
    if (kind === 'video' && (Number.isInteger(f.durationMs) || Number.isInteger(f.frames))) {
      s.video = {
        durationMs: Number(f.durationMs) || 0,
        frames: Number(f.frames) || 0,
        width: Number(f.width) || s.video?.width || 0,
        height: Number(f.height) || s.video?.height || 0,
      };
    }
    return s;
  }

  /**
   * v1 -> v2: adopts the 1.0 entry of the same file (kind, name and size),
   * keeping its stored file. Prefers an entry from the same address, then a
   * synced one, then the oldest.
   * @param {Identity} id @param {MediaKind} kind @param {ListedFile} f @param {string} key
   * @returns {StoredItem | null}
   */
  migrate(id, kind, f, key) {
    const candidates = [...this.items.values()].filter((o) => o.glassesId === null && o.kind === kind && o.name === f.name && o.sizeBytes === f.sizeBytes);
    if (!candidates.length) return null;
    candidates.sort(
      (a, b) =>
        Number(b.device === id.label) - Number(a.device === id.label) ||
        Number(b.status === 'synced') - Number(a.status === 'synced') ||
        a.firstSeenAt - b.firstSeenAt,
    );
    const o = candidates[0];
    this.backupIndex();
    this.items.delete(o.key);
    this.aliases.set(o.key, key);
    this.priority = this.priority.map((k) => (k === o.key ? key : k));
    o.legacyKey = o.key;
    o.key = key;
    o.glassesId = id.glassesId;
    o.cardId = id.cardId ?? null;
    this.items.set(key, o);
    this.log(`library: ${o.name} now identified by the glasses and card (no download)`);
    this.scheduleSave();
    return o;
  }

  /**
   * Lists the card and queues what is missing. A listing already running is
   * joined (`fresh`: one that starts after it).
   * @param {{ full?: boolean, fresh?: boolean }} [opts]
   * @returns {Promise<ReturnType<MediaLibrary['status']>>}
   */
  reconcile(opts = {}) {
    if (this.listingPromise) {
      return opts.fresh ? this.listingPromise.then(() => this.reconcile({ full: opts.full })) : this.listingPromise;
    }
    if (this.stopped || !this.identity() || !this.session.hasCode() || this.session.wrongDevice) return Promise.resolve(this.status());
    this.listing = true;
    this.listingPromise = (async () => {
      try {
        // v2: the cardId may have changed (another card) since the last check.
        if (this.session.gateway.info?.mode === 'v2') await this.session.gateway.refreshInfo().catch(() => {});
        if (this.session.gateway.info?.mode === 'v2' && this.session.gateway.info.bootId === null) throw new GlassesStarting();
        const id = this.identity();
        if (!id || (id.v2 && this.session.boundDeviceId && id.glassesId !== this.session.boundDeviceId)) throw new Error('other glasses answer at this address');
        const scope = `${id.glassesId}~${id.cardId}`;
        const full = !id.v2 || opts.full === true || this.now() - (this.lastFullAt.get(scope) ?? -Infinity) >= this.fullReconcileMs;
        let complete = true;
        for (const kind of /** @type {MediaKind[]} */ (['photo', 'video'])) {
          const done = id.v2 && !full && this.cursors[scope] ? await this.listAfter(id, kind) : await this.listKind(id, kind);
          if (!done) complete = false;
        }
        if (complete) {
          if (id.v2 && full) this.lastFullAt.set(scope, this.now());
          if (!id.v2) this.fullyListed.add(id.label);
        }
        this.lastSyncAt = this.now();
        if (this.lastError?.startsWith('Listing')) this.lastError = null;
        this.scheduleSave();
      } catch (err) {
        if (err instanceof GlassesStarting) this.listAgainSoon();
        else this.lastError = `Listing the microSD card failed: ${errorText(err)}`;
      } finally {
        this.listing = false;
        this.listingPromise = null;
      }
      this.kick();
      return this.status();
    })();
    return this.listingPromise;
  }

  /** One listing retry after STARTING_RETRY_MS (the glasses were still starting). */
  listAgainSoon() {
    if (this.startingTimer || this.stopped) return;
    this.startingTimer = setTimeout(() => {
      this.startingTimer = null;
      if (!this.stopped) void this.reconcile();
    }, this.startingRetryMs);
    this.startingTimer.unref?.();
  }

  /** @param {Identity} id @param {MediaKind} kind @param {number} id2 */
  advanceCursor(id, kind, id2) {
    const scope = `${id.glassesId}~${id.cardId}`;
    const c = (this.cursors[scope] ??= { photo: 0, video: 0 });
    if (id2 > c[kind]) c[kind] = id2;
  }

  /**
   * v2 incremental discovery: files after the highest id listed, oldest first.
   * @param {Identity} id @param {MediaKind} kind @returns {Promise<boolean>}
   */
  async listAfter(id, kind) {
    const base = kind === 'photo' ? '/api/photos' : '/api/videos';
    const field = kind === 'photo' ? 'photos' : 'videos';
    const scope = `${id.glassesId}~${id.cardId}`;
    let after = this.cursors[scope]?.[kind] ?? 0;
    for (let pages = 0; pages < 20_000; pages++) {
      const res = await this.session.deviceFetch({ method: 'GET', path: `${base}?after=${after}&limit=${PAGE[kind]}`, timeoutMs: 10_000 });
      if (res.status !== 200) throw new Error(`HTTP ${res.status} from ${base}?after`);
      /** @type {any} */
      const body = JSON.parse(res.body.toString('utf8'));
      const list = Array.isArray(body?.[field]) ? body[field] : [];
      let top = after;
      for (const f of list) {
        this.upsert(id, kind, f);
        if (Number.isInteger(f?.id) && f.id > top) top = f.id;
      }
      if (top <= after) return true; // nothing newer (or a device that ignores `after`)
      this.advanceCursor(id, kind, top);
      after = top;
      if (!body?.more) return true;
    }
    return false;
  }

  /**
   * The full listing, newest first. v1: after the first complete listing, a
   * page whose files are all known ends it (as in 1.0).
   * @param {Identity} id @param {MediaKind} kind @returns {Promise<boolean>} true when listed to the end
   */
  async listKind(id, kind) {
    const base = kind === 'photo' ? '/api/photos' : '/api/videos';
    const field = kind === 'photo' ? 'photos' : 'videos';
    let before = 0;
    for (let pages = 0; pages < 20_000; pages++) {
      const res = await this.session.deviceFetch({ method: 'GET', path: `${base}?limit=${PAGE[kind]}${before ? `&before=${before}` : ''}`, timeoutMs: 10_000 });
      if (res.status !== 200) throw new Error(`HTTP ${res.status} from ${base}`);
      /** @type {any} */
      const body = JSON.parse(res.body.toString('utf8'));
      const list = Array.isArray(body?.[field]) ? body[field] : [];
      let allKnown = list.length > 0;
      for (const f of list) {
        if (!this.items.has(MediaLibrary.keyOf(id, kind, f))) allKnown = false;
        this.upsert(id, kind, f);
        if (id.v2 && Number.isInteger(f?.id)) this.advanceCursor(id, kind, f.id);
      }
      if (!body?.more || list.length === 0) return true;
      if (!id.v2 && allKnown && this.fullyListed.has(id.label)) return true;
      const last = list[list.length - 1]?.id;
      if (!Number.isInteger(last) || last <= 1 || (before !== 0 && last >= before)) return true;
      before = last;
    }
    return false;
  }

  /**
   * Makes sure a file is in the library, downloading it first if needed
   * (jobs call this). Resolves with the synced item or rejects with the
   * reason. A listing in progress is awaited, then one more listing runs,
   * so a file that was just taken is not reported missing.
   * @param {MediaKind} kind @param {number} mediaId @param {{ timeoutMs?: number, signal?: AbortSignal }} [options]
   */
  async ensure(kind, mediaId, options = {}) {
    const id = this.identity();
    if (!id) throw new LibraryError('NotConnected', 409, 'No VisionX is connected.');
    const find = () =>
      [...this.items.values()].filter((s) => MediaLibrary.belongs(s, id) && s.kind === kind && s.deviceId === mediaId).sort(MediaLibrary.compare)[0] ?? null;
    let s = find();
    if (!s) {
      await this.reconcile();
      s = find();
    }
    if (!s) {
      await this.reconcile({ fresh: true });
      s = find();
    }
    if (options.signal?.aborted) throw new LibraryError('Cancelled', 499, 'Cancelled.');
    if (!s) throw new LibraryError('NotFound', 404, `${kind === 'photo' ? 'Photo' : 'Video'} #${mediaId} is not on the microSD card.`);
    return this.waitSynced(s.key, options.timeoutMs ?? 120_000, options.signal);
  }

  /**
   * Resolves when the item is synced (downloading it first, ahead of the
   * queue). Rejects on a new failure, low space, the timeout or `signal`.
   * @param {string} key @param {number} [timeoutMs] @param {AbortSignal} [signal] @returns {Promise<Item>}
   */
  waitSynced(key, timeoutMs = 120_000, signal) {
    const s = this.items.get(this.resolve(key));
    if (!s) return Promise.reject(new LibraryError('NotFound', 404, 'No such item in the library.'));
    if (s.status === 'synced') return Promise.resolve(publicItem(s));
    if (signal?.aborted) return Promise.reject(new LibraryError('Cancelled', 499, 'Cancelled.'));
    if (s.status === 'removed' || s.status === 'failed') {
      s.status = 'pending';
      s.attempts = 0;
      s.permanent = false;
    }
    s.nextRetryAt = null;
    const startAttempts = s.attempts;
    if (!this.priority.includes(s.key)) this.priority.push(s.key);
    this.kick();
    return new Promise((resolve, reject) => {
      const done = () => {
        clearTimeout(timer);
        this.off('changed', onChange);
        signal?.removeEventListener('abort', onAbort);
      };
      const timer = setTimeout(() => {
        done();
        reject(new LibraryError('Timeout', 504, `${s.name} was not downloaded in time${s.error ? ` (${s.error})` : ''}.`));
      }, timeoutMs);
      const onAbort = () => {
        done();
        reject(new LibraryError('Cancelled', 499, `Waiting for ${s.name} was cancelled.`));
      };
      signal?.addEventListener('abort', onAbort, { once: true });
      const onChange = (/** @type {Item} */ item) => {
        if (item.key !== s.key) return;
        if (item.status === 'synced') {
          done();
          resolve(item);
        } else if (this.lowSpace) {
          done();
          reject(new LibraryError('LowDiskSpace', 507, this.lastError ?? 'The Mac has too little free space.'));
        } else if (item.status === 'failed' || (item.status === 'pending' && item.attempts > startAttempts)) {
          done();
          reject(new LibraryError('DownloadFailed', 502, `${item.name} could not be copied from the glasses: ${item.error ?? 'unknown error'}.`));
        }
      };
      this.on('changed', onChange);
    });
  }

  // ---- downloading ------------------------------------------------------------

  /** Starts the next download if nothing is running. */
  kick() {
    if (this.active || this.stopped) return;
    const next = this.nextItem();
    if (!next) return;
    this.active = next;
    void this.download(next).finally(() => {
      this.active = null;
      if (!this.stopped) setImmediate(() => this.kick());
    });
  }

  /** @returns {StoredItem | null} */
  nextItem() {
    const now = this.now();
    const id = this.identity();
    if (!id || !this.session.hasCode() || this.session.wrongDevice || this.session.recording) return null;
    const ready = (/** @type {StoredItem} */ s) => s.status === 'pending' && MediaLibrary.belongs(s, id) && (s.nextRetryAt === null || s.nextRetryAt <= now);
    for (const key of this.priority) {
      const s = this.items.get(key);
      if (s && ready(s)) return s;
    }
    const candidates = [...this.items.values()].filter(ready).sort(MediaLibrary.compare);
    if (candidates.length) return candidates[0];
    // Wake up for the earliest back-off.
    const waits = [...this.items.values()].filter((s) => s.status === 'pending' && s.nextRetryAt !== null).map((s) => /** @type {number} */ (s.nextRetryAt));
    if (waits.length && !this.wakeTimer) {
      this.wakeTimer = setTimeout(() => {
        this.wakeTimer = null;
        this.kick();
      }, Math.max(100, Math.min(...waits) - now));
      this.wakeTimer.unref?.();
    }
    return null;
  }

  /** @param {StoredItem} s */
  dropPart(s) {
    if (s.part) fs.rmSync(path.join(this.root, s.part), { force: true });
    s.part = null;
    s.partBytes = 0;
  }

  /** @param {StoredItem} s */
  async download(s) {
    const id = this.identity();
    if (!id) return;
    const free = this.freeBytesOf(this.root);
    if (free !== null && free - (s.sizeBytes - s.partBytes) < this.minFreeBytes) {
      this.lowSpace = true;
      this.lastError = `The Mac has too little free space (${Math.round(free / 1e6)} MB free, ${Math.round(this.minFreeBytes / 1e6)} MB must stay free). Sync is paused.`;
      s.nextRetryAt = this.now() + 60_000;
      this.emit('changed', publicItem(s));
      return;
    }
    this.lowSpace = false;
    const limit = s.kind === 'photo' ? MAX_PHOTO_BYTES : MAX_VIDEO_BYTES;
    if (s.sizeBytes > limit) {
      this.failItem(s, `The file is larger than the ${Math.round(limit / 1048576)} MB the library accepts.`, true);
      return;
    }
    const relDir = path.join(s.kind === 'photo' ? 'photos' : 'videos', s.glassesId ? deviceSlug(s.glassesId) : deviceSlug(s.device));
    await fs.promises.mkdir(path.join(this.root, relDir), { recursive: true, mode: 0o700 });
    s.part ??= path.join(relDir, `.${hashOf(s.key)}.part`);
    const partFile = path.join(this.root, s.part);
    const controller = new AbortController();
    this.transfer = { key: s.key, name: s.name, kind: s.kind, bytes: s.partBytes, totalBytes: s.sizeBytes, resumedFrom: 0, startedAt: this.now(), controller };
    s.status = 'downloading';
    s.error = null;
    this.emit('changed', publicItem(s));
    try {
      await this.fetchTo(s, partFile, id.v2, controller.signal);
      s.status = 'verifying';
      this.emit('changed', publicItem(s));
      const { sha256, problem } = await this.verify(s, partFile, id.v2);
      await this.commit(s, partFile, relDir, sha256, problem);
    } catch (err) {
      if (controller.signal.aborted && (controller.signal.reason === 'paused' || controller.signal.reason === 'stopped')) {
        // Recording started (or the gateway stops): not a failure; resumes later.
        s.status = 'pending';
        s.partBytes = await sizeOf(partFile);
        this.log(`library: ${s.name} paused at ${s.partBytes} of ${s.sizeBytes} bytes (${controller.signal.reason === 'paused' ? 'the glasses are recording' : 'the gateway stops'})`);
        this.scheduleSave();
        this.emit('changed', publicItem(s));
        return;
      }
      if (err instanceof VerifyError && err.discard) this.dropPart(s);
      else if (!id.v2) this.dropPart(s); // v1 cannot resume
      else s.partBytes = await sizeOf(partFile);
      this.failItem(s, errorText(err), err instanceof VerifyError && err.permanent, err instanceof VerifyError ? err.maxAttempts : MAX_ATTEMPTS);
    } finally {
      this.transfer = null;
    }
  }

  /** @param {StoredItem} s @param {number} start */
  request(s, start) {
    return this.session.deviceStream({
      path: `/api/${s.kind === 'photo' ? 'photos' : 'videos'}/${s.deviceId}`,
      timeoutMs: 15_000,
      headers: start > 0 ? { Range: `bytes=${start}-` } : {},
    });
  }

  /**
   * Streams the file into `part`, resuming it with Range when possible.
   * @param {StoredItem} s @param {string} part @param {boolean} canResume @param {AbortSignal} signal
   */
  async fetchTo(s, part, canResume, signal) {
    let start = canResume ? await sizeOf(part) : 0;
    if (start > s.sizeBytes) start = 0;
    if (start === s.sizeBytes) return; // complete before a restart: verify it
    let res = await this.request(s, start);
    if (start > 0) {
      const range = parseContentRange(res.headers['content-range']);
      if (res.statusCode === 206 && range && range.first === start && range.total === s.sizeBytes && range.last === s.sizeBytes - 1) {
        /* resume */
      } else if (res.statusCode === 200) {
        start = 0; // the whole file: restart from 0 with this response
      } else {
        res.destroy();
        this.log(`library: ${s.name}: the glasses did not resume at byte ${start} (HTTP ${res.statusCode}); downloading from the start`);
        start = 0;
        res = await this.request(s, 0);
      }
    }
    if (res.statusCode !== (start > 0 ? 206 : 200)) {
      res.resume();
      if (res.statusCode === 404) throw new VerifyError('the file is no longer on the microSD card', { permanent: true, discard: true });
      throw new Error(`the glasses answered HTTP ${res.statusCode}`);
    }
    if (this.transfer) {
      this.transfer.resumedFrom = start;
      this.transfer.bytes = start;
    }
    if (start > 0) this.log(`library: ${s.name}: resuming at byte ${start} of ${s.sizeBytes}`);
    const out = fs.createWriteStream(part, { flags: start > 0 ? 'a' : 'w', mode: 0o600 });
    let bytes = start;
    let savedAt = start;
    await new Promise((resolve, reject) => {
      let finished = false;
      const finish = (/** @type {Error | null} */ err) => {
        if (finished) return;
        finished = true;
        clearTimeout(idle);
        signal.removeEventListener('abort', onAbort);
        if (err) {
          res.destroy();
          out.end(() => reject(err));
          return;
        }
        out.end(() => (bytes === s.sizeBytes ? resolve(undefined) : reject(new Error(`received ${bytes} bytes, the card listed ${s.sizeBytes}`))));
      };
      const onAbort = () => finish(new Error('the transfer was stopped'));
      signal.addEventListener('abort', onAbort, { once: true });
      let idle = setTimeout(() => finish(new Error('the transfer stalled')), IDLE_TIMEOUT_MS);
      res.on('data', (chunk) => {
        if (finished) return;
        bytes += chunk.length;
        if (bytes > s.sizeBytes) return finish(new VerifyError(`more data than the ${s.sizeBytes} bytes listed`, { permanent: false, discard: true }));
        s.partBytes = bytes;
        if (this.transfer) this.transfer.bytes = bytes;
        if (bytes - savedAt >= SAVE_PROGRESS_BYTES) {
          savedAt = bytes;
          this.scheduleSave();
        }
        if (!out.write(chunk)) {
          res.pause();
          out.once('drain', () => res.resume());
        }
        clearTimeout(idle);
        idle = setTimeout(() => finish(new Error('the transfer stalled')), IDLE_TIMEOUT_MS);
      });
      res.on('end', () => finish(null));
      res.on('aborted', () => finish(new Error('the transfer was cut off')));
      res.on('error', () => finish(new Error('the transfer was cut off')));
      res.on('close', () => finish(new Error('the transfer was cut off'))); // no-op after 'end'
      out.on('error', (err) => finish(new Error(`the file could not be written (${/** @type {any} */ (err).code ?? 'error'})`)));
    });
  }

  /**
   * Size, then CRC-32 (v2, when listed), then the JPEG or AVI structure.
   * One read pass for the SHA-256 and the CRC.
   * @param {StoredItem} s @param {string} file @param {boolean} v2
   */
  async verify(s, file, v2) {
    const size = await sizeOf(file);
    if (size !== s.sizeBytes) throw new VerifyError(`received ${size} bytes, the card listed ${s.sizeBytes}`, { permanent: false, discard: true });
    const useCrc = v2 && s.crc32 !== null && s.crcOffset !== null;
    const offset = s.crcOffset ?? 0;
    const hash = crypto.createHash('sha256');
    let crc = 0;
    let pos = 0;
    for await (const chunk of fs.createReadStream(file, { highWaterMark: 256 * 1024 })) {
      const buf = /** @type {Buffer} */ (chunk);
      hash.update(buf);
      if (useCrc && pos + buf.length > offset) crc = zlib.crc32(pos >= offset ? buf : buf.subarray(offset - pos), crc);
      pos += buf.length;
    }
    if (useCrc) {
      const got = (crc >>> 0).toString(16).padStart(8, '0');
      if (got !== s.crc32) throw new VerifyError(`the CRC-32 check failed (${got}, the card listed ${s.crc32}): the copy differs from the original and was discarded`, { permanent: false, discard: true });
    }
    const problem = await this.checkStructure(s, file, size);
    if (problem && !useCrc) {
      throw new VerifyError(`${problem.detail} Without a CRC-32 from the glasses a transfer error cannot be told apart from a damaged file on the card, so the copy was discarded.`, {
        permanent: false,
        discard: true,
        maxAttempts: STRUCTURE_ATTEMPTS,
      });
    }
    return { sha256: hash.digest('hex'), problem };
  }

  /**
   * JPEG SOI/EOI or the AVI structure. Null when sound.
   * @param {StoredItem} s @param {string} file @param {number} size @returns {Promise<StructureProblem | null>}
   */
  async checkStructure(s, file, size) {
    if (s.kind === 'photo') return (await checkFileStructure('photo', file, size)).problem;
    try {
      const { problem, video } = await checkFileStructure('video', file, size);
      if (video && !s.video) s.video = video;
      return problem;
    } catch (err) {
      throw new VerifyError(`the copy could not be read (${errorText(err)})`, { permanent: false, discard: true });
    }
  }

  /**
   * fsync, link to a free name (never replacing a file), write the index,
   * then report the item synced.
   * @param {StoredItem} s @param {string} part @param {string} relDir @param {string} sha256
   * @param {StructureProblem | null} problem the card file's own damage (CRC-32 matched)
   */
  async commit(s, part, relDir, sha256, problem) {
    const fh = await fs.promises.open(part, 'r+');
    try {
      await fh.sync();
    } finally {
      await fh.close();
    }
    const dir = path.join(this.root, relDir);
    let fileName = '';
    for (let tries = 0; ; tries++) {
      fileName = this.freeName(dir, s);
      try {
        await fs.promises.link(part, path.join(dir, fileName)); // fails if the name exists
        break;
      } catch (err) {
        if (/** @type {any} */ (err).code !== 'EEXIST' || tries >= 5) throw new Error(`the file could not be stored (${/** @type {any} */ (err).code ?? 'error'})`);
      }
    }
    await fs.promises.unlink(part);
    await syncDir(dir);
    /** @type {Partial<StoredItem>} */
    const done = {
      file: path.join(relDir, fileName),
      part: null,
      partBytes: 0,
      status: 'synced',
      sha256,
      syncedAt: this.now(),
      error: null,
      nextRetryAt: null,
      integrity: problem ? 'damaged' : 'ok',
      damagedReason: problem?.reason ?? null,
      damagedDetail: problem?.detail ?? null,
    };
    this.priority = this.priority.filter((k) => k !== s.key);
    this.lastSuccessAt = /** @type {number} */ (done.syncedAt);
    // The index says synced on disk before anyone is shown synced.
    const written = await this.persist({ ...s, ...done });
    Object.assign(s, done);
    this.transfer = null;
    if (this.lastError && !this.lastError.startsWith('Listing')) this.lastError = null;
    if (!written) await this.persist(); // a newer save overtook it: write again with the synced state
    this.log(
      `library: ${s.name} copied and verified (${s.sizeBytes} bytes${s.crc32 ? ', CRC-32 ok' : ''})` +
        (problem ? `; the card's file itself is damaged (${problem.reason}: ${problem.detail}), kept as an exact copy` : ''),
    );
    this.emit('changed', publicItem(s));
    if (s.kind === 'video' && !problem) void this.poster(s.key).catch(() => {});
  }

  /** @param {StoredItem} s @param {string} message @param {boolean} permanent @param {number} [maxAttempts] */
  failItem(s, message, permanent, maxAttempts = MAX_ATTEMPTS) {
    s.attempts += 1;
    s.error = message;
    if (permanent || s.attempts >= maxAttempts) {
      s.status = 'failed';
      s.permanent = permanent;
      s.nextRetryAt = null;
    } else {
      s.status = 'pending';
      s.nextRetryAt = this.now() + this.backoff[Math.min(s.attempts - 1, this.backoff.length - 1)];
    }
    this.lastError = `${s.name}: ${message}`;
    this.log(`library: ${s.name} not copied (attempt ${s.attempts}): ${message}`);
    this.scheduleSave();
    this.emit('changed', publicItem(s));
  }

  /** A file name in `dir` not used by another item. @param {string} dir @param {StoredItem} s */
  freeName(dir, s) {
    const ext = path.extname(s.name);
    const base = s.name.slice(0, -ext.length);
    const taken = (/** @type {string} */ n) =>
      fs.existsSync(path.join(dir, n)) || [...this.items.values()].some((o) => o.key !== s.key && o.file && path.basename(o.file) === n && path.dirname(path.join(this.root, o.file)) === dir);
    if (!taken(s.name)) return s.name;
    for (let i = 1; i < 1000; i++) {
      const n = `${base}-${s.sizeBytes}${i > 1 ? `-${i}` : ''}${ext}`;
      if (!taken(n)) return n;
    }
    return `${base}-${crypto.randomBytes(4).toString('hex')}${ext}`;
  }

  // ---- posters ----------------------------------------------------------------------

  /** @param {StoredItem} s */
  posterPath(s) {
    return path.join(this.root, 'posters', `${hashOf(s.key)}.jpg`);
  }

  /**
   * The video's first valid frame as a JPEG file (made once, then cached).
   * @param {string} key @returns {Promise<string>}
   */
  async poster(key) {
    const s = this.items.get(this.resolve(key));
    if (!s || s.kind !== 'video') throw new LibraryError('NotFound', 404, 'No such video in the library.');
    const file = this.filePath(s.key);
    if (!file) throw new LibraryError('NotSynced', 404, `${s.name} is not on this Mac (${s.status}).`);
    const target = this.posterPath(s);
    if (await exists(target)) return target;
    return withAviSlot(async () => {
      if (await exists(target)) return target;
      const { buf, video } = await readAviFile(file);
      const [start, len] = video.frames[0];
      await fs.promises.mkdir(path.dirname(target), { recursive: true, mode: 0o700 });
      const temp = `${target}.${process.pid}.tmp`;
      await fs.promises.writeFile(temp, buf.subarray(start, start + len), { mode: 0o600 });
      await fs.promises.rename(temp, target);
      return target;
    });
  }

  // ---- thumbnails (the website's grid) ------------------------------------------------

  /** @param {StoredItem} s */
  thumbPath(s) {
    return path.join(this.root, 'thumbs', `${hashOf(s.key)}.jpg`);
  }

  /**
   * A small JPEG for the grid: a video's poster, or a photo scaled to at
   * most THUMB_EDGE_PX (cached). Never the full photo, unless it is already
   * that small.
   * @param {string} key
   */
  async thumbnail(key) {
    const s = this.items.get(this.resolve(key));
    if (!s) throw new LibraryError('NotFound', 404, 'No such item in the library.');
    if (s.kind === 'video') return this.poster(key);
    const file = this.filePath(s.key);
    if (!file) throw new LibraryError('NotSynced', 404, `${s.name} is not on this Mac (${s.status}).`);
    const target = this.thumbPath(s);
    if (await exists(target)) return target;
    const make = this.thumbnailer;
    if (!make) throw new LibraryError('NoThumbnail', 501, 'Thumbnails are made with macOS’s sips, which is not available here.');
    return withThumbSlot(async () => {
      if (await exists(target)) return target;
      await fs.promises.mkdir(path.dirname(target), { recursive: true, mode: 0o700 });
      const temp = `${target}.${process.pid}.tmp`;
      try {
        const size = jpegSize(await fs.promises.readFile(file));
        if (size && size.width <= THUMB_EDGE_PX && size.height <= THUMB_EDGE_PX) await fs.promises.copyFile(file, temp);
        else await make(file, temp);
        await fs.promises.chmod(temp, 0o600);
        await fs.promises.rename(temp, target);
        return target;
      } catch {
        await fs.promises.rm(temp, { force: true });
        throw new LibraryError('NoThumbnail', 422, `No thumbnail could be made for ${s.name}.`);
      }
    });
  }
}

/** The glasses are still starting (bootId null): list again shortly, not an error. */
class GlassesStarting extends Error {}

class VerifyError extends Error {
  /** @param {string} message @param {{ permanent: boolean, discard: boolean, maxAttempts?: number }} how */
  constructor(message, how) {
    super(message);
    this.permanent = how.permanent;
    this.discard = how.discard;
    this.maxAttempts = how.maxAttempts ?? MAX_ATTEMPTS;
  }
}

/** "bytes N-M/T" @param {unknown} header */
function parseContentRange(header) {
  const m = typeof header === 'string' ? /^bytes (\d+)-(\d+)\/(\d+)$/.exec(header.trim()) : null;
  return m ? { first: Number(m[1]), last: Number(m[2]), total: Number(m[3]) } : null;
}

/** @param {string} file */
async function sizeOf(file) {
  try {
    return (await fs.promises.stat(file)).size;
  } catch {
    return 0;
  }
}

/** @param {string} file */
function sizeSync(file) {
  try {
    return fs.statSync(file).size;
  } catch {
    return 0;
  }
}

/** @param {string} file */
async function exists(file) {
  try {
    await fs.promises.access(file);
    return true;
  } catch {
    return false;
  }
}

/** Makes a rename or link durable (best effort; not every file system allows it). @param {string} dir */
async function syncDir(dir) {
  try {
    const fh = await fs.promises.open(dir, 'r');
    try {
      await fh.sync();
    } finally {
      await fh.close();
    }
  } catch {
    /* best effort */
  }
}

/** @param {string} dir */
function defaultFreeBytes(dir) {
  try {
    const s = fs.statfsSync(dir);
    return Number(s.bavail) * Number(s.bsize);
  } catch {
    return null;
  }
}

/** @param {unknown} err */
function errorText(err) {
  const code = /** @type {{ code?: string }} */ (err)?.code;
  if (code === 'DeviceTimeout') return 'the glasses did not answer in time';
  if (code === 'DeviceUnreachable') return 'the glasses cannot be reached';
  if (code === 'WrongDevice') return 'other glasses answer at this address';
  return err instanceof Error ? err.message : 'unknown error';
}
