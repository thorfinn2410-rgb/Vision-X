// Text → OLED image pages for POST /api/display/bitmap.
//
// The browser draws the text with this computer's fonts (it shapes complex
// scripts such as Devanagari and Telugu correctly), the result is reduced to
// 1 bit per pixel, and each 128 x 64 page is packed in the SSD1306 page
// layout the firmware expects (lib/HttpApi, API.md): 8 bands of 128 column
// bytes, band b covering rows 8b..8b+7, bit 0 = the top row of the band.
// 1–8 pages of exactly 1024 bytes.

export const OLED_WIDTH = 128;
export const OLED_HEIGHT = 64;
export const PAGE_BYTES = 1024;
export const MAX_PAGES = 8;

export const OLED_FONT_STACK =
  '"Noto Sans", "Noto Sans Devanagari", "Noto Sans Telugu", "Kohinoor Devanagari", "Kohinoor Telugu", ' +
  '"Nirmala UI", "Mangal", "Gautami", system-ui, sans-serif';

export interface BitmapOptions {
  fontSizePx: number;
  lineHeightPx: number;
  /** Luminance threshold 0–255 for an "on" pixel. */
  threshold: number;
}

export const DEFAULT_BITMAP_OPTIONS: BitmapOptions = { fontSizePx: 13, lineHeightPx: 16, threshold: 110 };

export interface RenderedPages {
  bytes: Uint8Array;
  pageCount: number;
  lines: string[];
  /** Text did not fit in 8 pages and was cut. */
  truncated: boolean;
}

/** Packs one 128 x 64 page from RGBA pixels (canvas ImageData layout). */
export function packPage(rgba: Uint8ClampedArray | Uint8Array, threshold = DEFAULT_BITMAP_OPTIONS.threshold): Uint8Array {
  if (rgba.length !== OLED_WIDTH * OLED_HEIGHT * 4) throw new Error('A page is 128 x 64 RGBA pixels');
  const out = new Uint8Array(PAGE_BYTES);
  for (let band = 0; band < 8; band++) {
    for (let x = 0; x < OLED_WIDTH; x++) {
      let byte = 0;
      for (let bit = 0; bit < 8; bit++) {
        const y = band * 8 + bit;
        const i = (y * OLED_WIDTH + x) * 4;
        const luminance = 0.299 * rgba[i] + 0.587 * rgba[i + 1] + 0.114 * rgba[i + 2];
        if (luminance > threshold) byte |= 1 << bit;
      }
      out[band * OLED_WIDTH + x] = byte;
    }
  }
  return out;
}

/** Reads pixel (x, y) of a packed page: what the panel will light. */
export function pixelOn(page: Uint8Array, x: number, y: number): boolean {
  return ((page[(y >> 3) * OLED_WIDTH + x] >> (y & 7)) & 1) === 1;
}

type Measure = (text: string) => number;

/** Splits text into grapheme clusters, so a cut never breaks a syllable. */
function graphemes(text: string): string[] {
  if (typeof Intl !== 'undefined' && 'Segmenter' in Intl) {
    const seg = new Intl.Segmenter(undefined, { granularity: 'grapheme' });
    return Array.from(seg.segment(text), (s) => s.segment);
  }
  return Array.from(text);
}

/** Word-wraps text to `maxWidth` pixels; overlong words break between graphemes. */
export function wrapToWidth(text: string, maxWidth: number, measure: Measure): string[] {
  const lines: string[] = [];
  for (const paragraph of text.replace(/\r/g, '').split('\n')) {
    const words = paragraph.split(/\s+/).filter(Boolean);
    let line = '';
    for (const word of words) {
      const candidate = line ? `${line} ${word}` : word;
      if (measure(candidate) <= maxWidth) {
        line = candidate;
        continue;
      }
      if (line) lines.push(line);
      line = '';
      if (measure(word) <= maxWidth) {
        line = word;
        continue;
      }
      for (const g of graphemes(word)) {
        if (line && measure(line + g) > maxWidth) {
          lines.push(line);
          line = '';
        }
        line += g;
      }
    }
    lines.push(line);
  }
  while (lines.length > 1 && lines[lines.length - 1] === '') lines.pop();
  return lines;
}

/**
 * Draws `text` into 1–8 pages. Needs a canvas (browser). The returned bytes
 * are exactly what is uploaded; previews are drawn from these bytes.
 */
export function renderTextPages(
  text: string,
  options: BitmapOptions = DEFAULT_BITMAP_OPTIONS,
  createCanvas: () => HTMLCanvasElement | OffscreenCanvas = defaultCanvas,
): RenderedPages {
  const canvas = createCanvas();
  canvas.width = OLED_WIDTH;
  canvas.height = OLED_HEIGHT;
  const g = canvas.getContext('2d', { willReadFrequently: true }) as CanvasRenderingContext2D | OffscreenCanvasRenderingContext2D | null;
  if (!g) throw new Error('This browser cannot draw on a canvas.');
  const font = `${options.fontSizePx}px ${OLED_FONT_STACK}`;
  g.font = font;
  const all = wrapToWidth(text, OLED_WIDTH - 2, (s) => g.measureText(s).width);
  const linesPerPage = Math.max(1, Math.floor(OLED_HEIGHT / options.lineHeightPx));
  const pageCount = Math.min(MAX_PAGES, Math.max(1, Math.ceil(all.length / linesPerPage)));
  const truncated = all.length > MAX_PAGES * linesPerPage;
  const lines = all.slice(0, pageCount * linesPerPage);
  const bytes = new Uint8Array(pageCount * PAGE_BYTES);
  const top = Math.max(0, Math.floor((options.lineHeightPx - options.fontSizePx) / 2));

  for (let p = 0; p < pageCount; p++) {
    g.fillStyle = '#000';
    g.fillRect(0, 0, OLED_WIDTH, OLED_HEIGHT);
    g.fillStyle = '#fff';
    g.font = font;
    g.textBaseline = 'top';
    for (let i = 0; i < linesPerPage; i++) {
      const line = lines[p * linesPerPage + i];
      if (line) g.fillText(line, 1, i * options.lineHeightPx + top);
    }
    const pixels = g.getImageData(0, 0, OLED_WIDTH, OLED_HEIGHT).data;
    bytes.set(packPage(pixels, options.threshold), p * PAGE_BYTES);
  }
  return { bytes, pageCount, lines, truncated };
}

function defaultCanvas(): HTMLCanvasElement | OffscreenCanvas {
  if (typeof OffscreenCanvas !== 'undefined') return new OffscreenCanvas(OLED_WIDTH, OLED_HEIGHT);
  return document.createElement('canvas');
}

/** Draws one packed page onto a canvas context at `scale` (preview). */
export function drawPage(ctx: CanvasRenderingContext2D, page: Uint8Array, scale: number, on = '#9fe7ff', off = '#05080a'): void {
  ctx.fillStyle = off;
  ctx.fillRect(0, 0, OLED_WIDTH * scale, OLED_HEIGHT * scale);
  ctx.fillStyle = on;
  for (let y = 0; y < OLED_HEIGHT; y++) {
    for (let x = 0; x < OLED_WIDTH; x++) {
      if (pixelOn(page, x, y)) ctx.fillRect(x * scale, y * scale, scale, scale);
    }
  }
}
