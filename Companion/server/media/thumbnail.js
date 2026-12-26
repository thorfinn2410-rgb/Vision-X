// @ts-check
// Photo thumbnails for the website's Media Library grid. They are made with
// macOS's own `sips` (no npm dependency), one at a time. Where `sips` is
// missing (not macOS) there is no thumbnail: the grid then shows a
// placeholder instead of loading the full photo.

import { execFile } from 'node:child_process';
import fs from 'node:fs';

/** The longest edge of a thumbnail (the glasses' photos are 640×480). */
export const THUMB_EDGE_PX = 256;
const SIPS = '/usr/bin/sips';

/** @typedef {(src: string, dest: string) => Promise<void>} Thumbnailer */

/** `sips` on macOS, else null. @returns {Thumbnailer | null} */
export function defaultThumbnailer() {
  if (process.platform !== 'darwin' || !fs.existsSync(SIPS)) return null;
  return (src, dest) =>
    new Promise((resolve, reject) => {
      const args = ['-Z', String(THUMB_EDGE_PX), '-s', 'format', 'jpeg', '-s', 'formatOptions', '70', src, '--out', dest];
      execFile(SIPS, args, { timeout: 15_000 }, (err) => (err ? reject(err) : resolve()));
    });
}

/**
 * The pixel size from a JPEG's start-of-frame marker, or null when the
 * bytes are not a readable JPEG.
 * @param {Buffer} buf
 * @returns {{ width: number, height: number } | null}
 */
export function jpegSize(buf) {
  if (buf.length < 4 || buf[0] !== 0xff || buf[1] !== 0xd8) return null;
  let i = 2;
  while (i + 9 < buf.length) {
    if (buf[i] !== 0xff) return null;
    const marker = buf[i + 1];
    if (marker === 0xff) {
      i += 1; // fill byte
      continue;
    }
    const len = buf.readUInt16BE(i + 2);
    // SOF0-SOF15, except DHT (C4), JPG (C8) and DAC (CC)
    if (marker >= 0xc0 && marker <= 0xcf && marker !== 0xc4 && marker !== 0xc8 && marker !== 0xcc) {
      return { height: buf.readUInt16BE(i + 5), width: buf.readUInt16BE(i + 7) };
    }
    if (marker === 0xda || len < 2) return null; // image data before any frame header
    i += 2 + len;
  }
  return null;
}

let tail = Promise.resolve();

/** One thumbnail at a time across the gateway. @template T @param {() => Promise<T>} task @returns {Promise<T>} */
export function withThumbSlot(task) {
  const run = tail.then(task, task);
  tail = run.then(
    () => undefined,
    () => undefined,
  );
  return run;
}
