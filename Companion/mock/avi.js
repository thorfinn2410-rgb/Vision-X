// @ts-check
// Builds an MJPEG AVI with the exact layout the firmware writes
// (lib/VideoFormat/AviFormat.cpp): a 224-byte header ending with the 'movi'
// FOURCC at byte 220, '00dc' frame chunks, and an 'idx1' index whose offsets
// are relative to that FOURCC. Used by the mock device and the tests only.

/**
 * @param {Uint8Array[]} frames  JPEG files
 * @param {{ width: number, height: number, microsPerFrame: number, withIndex?: boolean }} options
 * @returns {Uint8Array}
 */
export function buildAvi(frames, { width, height, microsPerFrame, withIndex = true }) {
  const span = (/** @type {number} */ len) => 8 + len + (len & 1);
  const moviBytes = frames.reduce((n, f) => n + span(f.length), 0);
  const indexBytes = withIndex ? 8 + frames.length * 16 : 0;
  const total = 224 + moviBytes + indexBytes;
  const out = new Uint8Array(total);
  const view = new DataView(out.buffer);
  const fourcc = (/** @type {number} */ at, /** @type {string} */ s) => {
    for (let i = 0; i < 4; i++) out[at + i] = s.charCodeAt(i);
  };
  const le32 = (/** @type {number} */ at, /** @type {number} */ v) => view.setUint32(at, v >>> 0, true);
  const le16 = (/** @type {number} */ at, /** @type {number} */ v) => view.setUint16(at, v, true);
  const maxFrame = frames.reduce((m, f) => Math.max(m, f.length), 0);

  fourcc(0, 'RIFF');
  le32(4, total - 8);
  fourcc(8, 'AVI ');
  fourcc(12, 'LIST');
  le32(16, 192);
  fourcc(20, 'hdrl');
  fourcc(24, 'avih');
  le32(28, 56);
  le32(32, microsPerFrame);
  le32(44, withIndex ? 0x10 : 0);
  le32(48, frames.length);
  le32(56, 1);
  le32(60, maxFrame);
  le32(64, width);
  le32(68, height);
  fourcc(88, 'LIST');
  le32(92, 116);
  fourcc(96, 'strl');
  fourcc(100, 'strh');
  le32(104, 56);
  fourcc(108, 'vids');
  fourcc(112, 'MJPG');
  le32(128, microsPerFrame);
  le32(132, 1000000);
  le32(140, frames.length);
  le32(144, maxFrame);
  le32(148, 0xffffffff);
  le16(160, width);
  le16(162, height);
  fourcc(164, 'strf');
  le32(168, 40);
  le32(172, 40);
  le32(176, width);
  le32(180, height);
  le16(184, 1);
  le16(186, 24);
  fourcc(188, 'MJPG');
  le32(192, width * height * 3);
  fourcc(212, 'LIST');
  le32(216, 4 + moviBytes);
  fourcc(220, 'movi');

  let at = 224;
  /** @type {number[]} */
  const offsets = [];
  for (const frame of frames) {
    offsets.push(at - 220);
    fourcc(at, '00dc');
    le32(at + 4, frame.length);
    out.set(frame, at + 8);
    at += span(frame.length);
  }
  if (withIndex) {
    fourcc(at, 'idx1');
    le32(at + 4, frames.length * 16);
    at += 8;
    frames.forEach((frame, i) => {
      fourcc(at, '00dc');
      le32(at + 4, 0x10);
      le32(at + 8, offsets[i]);
      le32(at + 12, frame.length);
      at += 16;
    });
  }
  return out;
}
