// @ts-check
// The hardened AVI parser (server/media/avi.js) on synthetic MJPEG AVIs
// built like the firmware's (mock/avi.js), plus damaged variants.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';
import { buildAvi } from '../mock/avi.js';
import { AviError, aviQueueLength, extractFrames, extractFramesFromFile, MAX_AVI_BYTES, parseAvi, readAviFile } from '../server/media/avi.js';

const frames = Array.from({ length: 8 }, (_, i) => new Uint8Array(readFileSync(new URL(`../mock/fixtures/frame-${i}.jpg`, import.meta.url))));
const avi = () => Buffer.from(buildAvi([...frames, ...frames], { width: 160, height: 120, microsPerFrame: 125000 }));

/** Inserts a JUNK chunk before LIST movi: 'movi' is no longer at byte 220. @param {Buffer} buf */
function withJunk(buf) {
  const junk = Buffer.alloc(8 + 36);
  junk.write('JUNK', 0, 'latin1');
  junk.writeUInt32LE(36, 4);
  const out = Buffer.concat([buf.subarray(0, 212), junk, buf.subarray(212)]);
  out.writeUInt32LE(out.length - 8, 4);
  return out;
}

describe('AVI parser', () => {
  it('walks the RIFF chunks instead of assuming the movi list at byte 220', () => {
    const v = parseAvi(withJunk(avi()));
    expect(v).toMatchObject({ width: 160, height: 120, microsPerFrame: 125000, totalFrames: 16, invalidFrames: 0, indexUsed: true });
    expect(v.frames).toHaveLength(16);
  });

  it('falls back to walking 00dc chunks when idx1 does not match the chunks', () => {
    const buf = avi();
    const v0 = parseAvi(buf);
    const idx = buf.lastIndexOf(Buffer.from('idx1'));
    buf.writeUInt32LE(3, idx + 8 + 8); // first entry points nowhere
    const v = parseAvi(buf);
    expect(v.indexUsed).toBe(false);
    expect(v.frames).toEqual(v0.frames);
  });

  it('returns frames in time order even when the index is out of order', () => {
    const buf = avi();
    const idx = buf.lastIndexOf(Buffer.from('idx1'));
    const entries = [];
    for (let i = 0; i < 16; i++) entries.push(Buffer.from(buf.subarray(idx + 8 + i * 16, idx + 8 + (i + 1) * 16)));
    entries.reverse().forEach((e, i) => e.copy(buf, idx + 8 + i * 16));
    const v = parseAvi(buf);
    expect(v.indexUsed).toBe(true);
    const starts = v.frames.map((f) => f[0]);
    expect([...starts].sort((a, b) => a - b)).toEqual(starts);
    const x = extractFrames(buf, 4);
    expect(x.frames.map((f) => f.index)).toEqual([0, 5, 10, 15]);
    expect(x.frames.map((f) => f.timeMs)).toEqual([0, 625, 1250, 1875]);
  });

  it('skips and counts invalid frames, and rejects a file that is mostly damaged', () => {
    const buf = avi();
    const v = parseAvi(buf);
    const breakFrame = (/** @type {number} */ i) => buf.fill(0, v.frames[i][0], v.frames[i][0] + 2); // no SOI
    breakFrame(3);
    breakFrame(7);
    const some = parseAvi(buf);
    expect(some).toMatchObject({ totalFrames: 16, invalidFrames: 2 });
    expect(some.slots).not.toContain(3);
    for (let i = 0; i < 12; i++) breakFrame(i);
    expect(() => parseAvi(buf)).toThrow(/only 4 of 16 video frames/i);
  });

  it('rejects a finalized file that was cut short, and reads an unfinalized one to its last complete frame', () => {
    const full = avi();
    expect(() => parseAvi(full.subarray(0, full.length - 500))).toThrow(AviError);
    expect(() => parseAvi(full.subarray(0, full.length - 500))).toThrow(/cut short/);
    // The firmware's placeholder header (empty movi list, RIFF size 224), cut in the last frame.
    const open = Buffer.from(buildAvi([...frames, ...frames], { width: 160, height: 120, microsPerFrame: 125000, withIndex: false }));
    open.writeUInt32LE(224, 4);
    open.writeUInt32LE(4, 216);
    const v = parseAvi(open.subarray(0, open.length - 100));
    expect(v).toMatchObject({ finalized: false, totalFrames: 15, invalidFrames: 0 });
  });

  it('rejects files that are not VisionX MJPEG AVIs', () => {
    expect(() => parseAvi(Buffer.from('RIFF....AVI garbage'))).toThrow(AviError);
    const notMjpeg = avi();
    notMjpeg.write('H264', 112, 'latin1');
    notMjpeg.write('H264', 188, 'latin1');
    expect(() => parseAvi(notMjpeg)).toThrow(/not MJPEG/);
  });

  it('refuses files over 64 MB before reading them, and reads files one at a time', async () => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-avi-'));
    const big = path.join(dir, 'big.avi');
    fs.writeFileSync(big, 'RIFF');
    fs.truncateSync(big, MAX_AVI_BYTES + 1); // sparse
    await expect(readAviFile(big)).rejects.toThrow(/over 64 MB/);
    const ok = path.join(dir, 'ok.avi');
    fs.writeFileSync(ok, avi());
    const runs = await Promise.all([1, 2, 3].map(() => extractFramesFromFile(ok, 3)));
    for (const r of runs) expect(r.frames.map((f) => f.index)).toEqual([0, 8, 15]);
    expect(aviQueueLength()).toBe(0);
    fs.rmSync(dir, { recursive: true, force: true });
  });
});
