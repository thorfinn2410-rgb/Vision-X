// @ts-check
// MJPEG-in-AVI reading for the files the firmware writes
// (lib/VideoFormat/AviFormat.cpp), used by sync verification, the /frames and
// /poster routes and AI frame extraction.
//
// The parser does not assume the firmware's fixed 224-byte layout: it walks
// the RIFF chunks to find the stream header ('hdrl'), the frames ('LIST
// movi') and the index ('idx1').
// - The index is used when every video entry points at a matching chunk
//   (offsets relative to the 'movi' FOURCC, or absolute); otherwise the
//   '00dc' chunks are walked.
// - Every frame must start with a JPEG SOI (FF D8) and end with an EOI (FF D9,
//   up to 16 bytes of padding allowed). Invalid frames are skipped and
//   counted; a file where fewer than half of the frames are valid is
//   rejected.
// - A finalized file whose header announces more data than the file holds is
//   cut short and rejected. An unfinalized file (the firmware's placeholder
//   header: an empty 'movi' list) is read up to its last complete chunk.
// - Files over 64 MB are refused (the firmware's 30 s limit gives < 10 MB).
// The firmware records no audio, so a video's sound is never analyzed.

import fs from 'node:fs';

/**
 * Short reason codes, stored on library items (`damagedReason`).
 * @typedef {'TooLarge' | 'NotAvi' | 'Truncated' | 'NotMjpeg' | 'NoFrameData' | 'NoValidFrames' | 'TooFewValidFrames'} AviErrorCode
 */
export class AviError extends Error {
  /** @param {string} message @param {AviErrorCode} code */
  constructor(message, code) {
    super(message);
    this.name = 'AviError';
    this.code = code;
  }
}

export const MAX_AVI_BYTES = 64 * 1024 * 1024;
const MIN_VALID_SHARE = 0.5;

/**
 * @typedef {{ width: number, height: number, microsPerFrame: number,
 *   frames: Array<[number, number]>, slots: number[], totalFrames: number,
 *   invalidFrames: number, indexUsed: boolean, finalized: boolean }} AviVideo
 * `frames`: [start, length] of each valid JPEG, in time order. `slots`: each
 * valid frame's position among all frame chunks (its time slot).
 */

/** @param {string} id */
const printable = (id) => /^[\x20-\x7e]{4}$/.test(id);
/** @param {string} id */
const isFrameTag = (id) => /^\d\d(dc|db)$/.test(id);

/**
 * @param {Buffer} buf
 * @returns {AviVideo}
 */
export function parseAvi(buf) {
  const size = buf.length;
  if (size > MAX_AVI_BYTES) throw new AviError(`The video is ${(size / 1048576).toFixed(1)} MB; videos over 64 MB are not read.`, 'TooLarge');
  const tag = (/** @type {number} */ o) => (o >= 0 && o + 4 <= size ? buf.toString('latin1', o, o + 4) : '');
  const u32 = (/** @type {number} */ o) => (o >= 0 && o + 4 <= size ? buf.readUInt32LE(o) : 0);
  if (size < 12 || tag(0) !== 'RIFF' || tag(8) !== 'AVI ') throw new AviError('This is not an AVI file (no RIFF/AVI signature).', 'NotAvi');
  const riffSize = u32(4);
  if (riffSize > 224 && 8 + riffSize > size) {
    throw new AviError(`The video is cut short: its header announces ${8 + riffSize} bytes, the file has ${size}.`, 'Truncated');
  }

  /**
   * Visits the chunks in [start, end) until visit returns false.
   * @param {number} start @param {number} end
   * @param {(id: string, data: number, len: number) => boolean | void} visit
   */
  const walk = (start, end, visit) => {
    let at = start;
    while (at + 8 <= end) {
      const id = tag(at);
      if (!printable(id)) return;
      const len = u32(at + 4);
      if (visit(id, at + 8, len) === false) return;
      const next = at + 8 + len + (len & 1);
      if (next <= at) return;
      at = next;
    }
  };

  let width = 0;
  let height = 0;
  let microsPerFrame = 0;
  let vids = false;
  let mjpg = false;
  let movi = -1;
  let moviEnd = -1;
  let finalized = true;
  let idx = -1;
  let idxLen = 0;
  walk(12, size, (id, data, len) => {
    if (id === 'LIST' && tag(data) === 'hdrl') {
      walk(data + 4, Math.min(data + len, size), (hid, hdata, hlen) => {
        if (hid === 'avih' && hlen >= 40) {
          microsPerFrame = u32(hdata);
          width = u32(hdata + 32);
          height = u32(hdata + 36);
        } else if (hid === 'LIST' && tag(hdata) === 'strl') {
          walk(hdata + 4, Math.min(hdata + hlen, size), (sid, sdata, slen) => {
            if (sid === 'strh' && slen >= 8 && tag(sdata) === 'vids') {
              vids = true;
              if (tag(sdata + 4).toUpperCase() === 'MJPG') mjpg = true;
            } else if (sid === 'strf' && slen >= 20) {
              if (!width) width = u32(sdata + 4);
              if (!height) height = Math.abs(buf.readInt32LE(sdata + 8));
              if (tag(sdata + 16).toUpperCase() === 'MJPG') mjpg = true;
            }
          });
        }
      });
    } else if (id === 'LIST' && tag(data) === 'movi') {
      movi = data; // the 'movi' FOURCC: idx1 offsets are relative to it
      if (len <= 4) {
        // The placeholder header of a recording that was never finalized.
        finalized = false;
        moviEnd = size;
        return false;
      }
      if (data + len > size) {
        throw new AviError(`The video is cut short: ${len} bytes of frames are announced, ${size - data} are in the file.`, 'Truncated');
      }
      moviEnd = data + len;
    } else if (id === 'idx1') {
      idx = data;
      idxLen = Math.min(len, size - data);
    }
  });
  if (!vids || !mjpg) throw new AviError('This AVI file is not MJPEG video (the VisionX format).', 'NotMjpeg');
  if (movi < 0) throw new AviError('The AVI file has no frame data (no LIST movi).', 'NoFrameData');

  /** @type {Array<{ start: number, len: number }>} */
  let chunks = [];
  let indexUsed = false;
  // 1. The index, when every video entry matches a chunk.
  if (idx >= 0 && idxLen >= 16) {
    /** @type {Array<{ start: number, len: number }>} */
    const list = [];
    /** @type {number | null} */
    let base = null;
    let ok = true;
    for (let e = idx; e + 16 <= idx + idxLen; e += 16) {
      const id = tag(e);
      if (!isFrameTag(id)) continue;
      const off = u32(e + 8);
      const len = u32(e + 12);
      if (base === null) base = tag(movi + off) === id ? movi : tag(off) === id ? 0 : -1;
      const at = base + off;
      if (base < 0 || tag(at) !== id || u32(at + 4) !== len || at + 8 + len > size) {
        ok = false;
        break;
      }
      list.push({ start: at + 8, len });
    }
    if (ok && list.length) {
      chunks = list;
      indexUsed = true;
    }
  }
  // 2. Walk the frame chunks (index missing or damaged).
  if (!indexUsed) {
    let at = movi + 4;
    while (at + 8 <= moviEnd) {
      const id = tag(at);
      if (!printable(id)) break;
      const len = u32(at + 4);
      if (id === 'LIST') {
        at += 12; // e.g. 'LIST rec ': step into it
        continue;
      }
      if (at + 8 + len > size) break; // the last chunk is incomplete
      if (isFrameTag(id)) chunks.push({ start: at + 8, len });
      const next = at + 8 + len + (len & 1);
      if (next <= at) break;
      at = next;
    }
  }
  // Time order is file order for a single MJPEG stream.
  chunks.sort((a, b) => a.start - b.start);
  chunks = chunks.filter((c, i) => i === 0 || c.start !== chunks[i - 1].start);

  /** @type {Array<[number, number]>} */
  const frames = [];
  /** @type {number[]} */
  const slots = [];
  chunks.forEach((c, i) => {
    if (validJpeg(buf, c.start, c.len)) {
      frames.push([c.start, c.len]);
      slots.push(i);
    }
  });
  if (!frames.length) throw new AviError('The video contains no readable JPEG frames (the file may be cut short or damaged).', 'NoValidFrames');
  if (frames.length < chunks.length * MIN_VALID_SHARE) {
    throw new AviError(`Only ${frames.length} of ${chunks.length} video frames are complete JPEG images: the file is damaged.`, 'TooFewValidFrames');
  }
  return {
    width,
    height,
    microsPerFrame: microsPerFrame || 125_000,
    frames,
    slots,
    totalFrames: chunks.length,
    invalidFrames: chunks.length - frames.length,
    indexUsed,
    finalized,
  };
}

/** SOI at the start, EOI in the last 16 bytes. @param {Buffer} buf @param {number} start @param {number} len */
function validJpeg(buf, start, len) {
  if (len < 4 || start + len > buf.length) return false;
  if (buf[start] !== 0xff || buf[start + 1] !== 0xd8) return false;
  for (let i = start + len - 2; i >= Math.max(start + 2, start + len - 16); i--) {
    if (buf[i] === 0xff && buf[i + 1] === 0xd9) return true;
  }
  return false;
}

/**
 * Picks up to `count` valid frames spread evenly over the video, in time
 * order, always including the first and (when count > 1) the last.
 * @param {Buffer} buf
 * @param {number} count 1-12
 * @returns {{ video: AviVideo, durationMs: number, skipped: number,
 *   frames: Array<{ index: number, timeMs: number, jpeg: Buffer }> }}
 */
export function extractFrames(buf, count) {
  const video = parseAvi(buf);
  const n = video.frames.length;
  const want = Math.max(1, Math.min(12, Math.trunc(count) || 1, n));
  /** @type {number[]} */
  const picks = [];
  for (let k = 0; k < want; k++) {
    const i = want === 1 ? 0 : Math.round((k * (n - 1)) / (want - 1));
    if (!picks.includes(i)) picks.push(i);
  }
  const frames = picks.map((i) => {
    const [start, len] = video.frames[i];
    const slot = video.slots[i];
    return { index: slot, timeMs: Math.round((slot * video.microsPerFrame) / 1000), jpeg: Buffer.from(buf.subarray(start, start + len)) };
  });
  return { video, durationMs: Math.round((video.totalFrames * video.microsPerFrame) / 1000), skipped: video.invalidFrames, frames };
}

// ---- files: async reads, one at a time ------------------------------------------

/** @type {Promise<unknown>} */
let tail = Promise.resolve();
let queued = 0;

/**
 * Runs `task` when no other AVI read is running (a global one-at-a-time
 * limit: each read holds up to 64 MB in memory).
 * @template T @param {() => Promise<T>} task @returns {Promise<T>}
 */
export function withAviSlot(task) {
  queued += 1;
  const run = tail.then(task, task);
  tail = run.then(
    () => (queued -= 1),
    () => (queued -= 1),
  );
  return run;
}

/** AVI reads waiting or running (diagnostics, tests). */
export function aviQueueLength() {
  return queued;
}

/** Reads and parses a video file (size checked before reading). @param {string} file */
export async function readAviFile(file) {
  const stat = await fs.promises.stat(file);
  if (stat.size > MAX_AVI_BYTES) throw new AviError(`The video is ${(stat.size / 1048576).toFixed(1)} MB; videos over 64 MB are not read.`, 'TooLarge');
  const buf = await fs.promises.readFile(file);
  return { buf, video: parseAvi(buf) };
}

/** extractFrames for a file, inside the global limiter. @param {string} file @param {number} count */
export function extractFramesFromFile(file, count) {
  return withAviSlot(async () => {
    const stat = await fs.promises.stat(file);
    if (stat.size > MAX_AVI_BYTES) throw new AviError(`The video is ${(stat.size / 1048576).toFixed(1)} MB; videos over 64 MB are not read.`, 'TooLarge');
    return extractFrames(await fs.promises.readFile(file), count);
  });
}
