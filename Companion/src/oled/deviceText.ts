// What the glasses do with text sent to POST /api/display, ported from the
// firmware (lib/DisplayManager/DisplayManager.cpp: foldText(), wrapWords(),
// showText()) so the preview shows the same line breaks and pages.
//
// The device font is 5x7 ASCII, 21 characters per line, 4 lines. Text that
// fits on 4 lines is shown as is; longer text is paged: 3 lines plus a page
// indicator ("      -- 2/5 --"), at most 24 lines (8 pages).

export const LINE_LENGTH = 21;
export const LINE_COUNT = 4;
export const TEXT_LINES = 24;
export const PAGE_LINES = LINE_COUNT - 1;
export const MAX_TEXT_PAGES = TEXT_LINES / PAGE_LINES; // 8

// ASCII stand-ins for characters the font lacks (kFolds in the firmware).
const FOLDS: Record<number, string> = {
  0x00a0: ' ', 0x00a1: '!', 0x00a9: '(c)', 0x00ab: '"', 0x00ae: '(R)', 0x00b0: 'deg', 0x00b7: '.', 0x00bb: '"',
  0x00bf: '?', 0x00c6: 'AE', 0x00c7: 'C', 0x00d0: 'D', 0x00d1: 'N', 0x00d7: 'x', 0x00d8: 'O', 0x00dd: 'Y',
  0x00de: 'Th', 0x00df: 'ss', 0x00e6: 'ae', 0x00e7: 'c', 0x00f0: 'd', 0x00f1: 'n', 0x00f7: '/', 0x00f8: 'o',
  0x00fd: 'y', 0x00fe: 'th', 0x00ff: 'y', 0x2010: '-', 0x2011: '-', 0x2012: '-', 0x2013: '-', 0x2014: '-',
  0x2015: '-', 0x2018: "'", 0x2019: "'", 0x201a: "'", 0x201b: "'", 0x201c: '"', 0x201d: '"', 0x201e: '"',
  0x2022: '*', 0x2026: '...', 0x2032: "'", 0x2033: '"', 0x20ac: 'EUR', 0x20b9: 'Rs', 0x2122: 'TM', 0x2212: '-',
};

// Base letters for U+00C0–U+00FF ('' = see FOLDS).
const LATIN1_BASE = 'AAAAAA\0CEEEEIIII\0NOOOOO\0\0UUUUY\0\0aaaaaa\0ceeeeiiii\0nooooo\0\0uuuuy\0y';

function isCombiningMark(cp: number): boolean {
  return (
    (cp >= 0x0300 && cp <= 0x036f) ||
    (cp >= 0x0900 && cp <= 0x0903) || (cp >= 0x093a && cp <= 0x094f) ||
    (cp >= 0x0951 && cp <= 0x0957) || (cp >= 0x0962 && cp <= 0x0963) ||
    (cp >= 0x0c00 && cp <= 0x0c04) || (cp >= 0x0c3c && cp <= 0x0c56) ||
    (cp >= 0x0c62 && cp <= 0x0c63) ||
    cp === 0x200c || cp === 0x200d || cp === 0xfe0f
  );
}

export interface FoldResult {
  text: string;
  /** Characters the device cannot draw (each shown as one '?'). */
  unsupported: number;
  truncated: boolean;
}

/** Folds UTF-8 text to the device's ASCII, like DisplayManager::foldText(). */
export function foldText(input: string, capacity = TEXT_LINES * (LINE_LENGTH + 1) + 2): FoldResult {
  let out = '';
  let unsupported = 0;
  let truncated = false;
  for (const ch of input) {
    const cp = ch.codePointAt(0) ?? 0;
    let mapped: string;
    if (cp < 0x80) {
      if (ch === '\n' || (cp >= 0x20 && cp <= 0x7e)) mapped = ch;
      else if (ch === '\t') mapped = ' ';
      else if (ch === '\r') mapped = '';
      else {
        mapped = '?';
        unsupported += 1;
      }
    } else if (isCombiningMark(cp)) {
      mapped = '';
    } else if (FOLDS[cp] !== undefined) {
      mapped = FOLDS[cp];
    } else if (cp >= 0xc0 && cp <= 0xff && LATIN1_BASE[cp - 0xc0] !== '\0') {
      mapped = LATIN1_BASE[cp - 0xc0];
    } else {
      mapped = '?';
      unsupported += 1;
    }
    if (out.length + mapped.length > capacity - 1) {
      truncated = true;
      break;
    }
    out += mapped;
  }
  return { text: out, unsupported, truncated };
}

const sanitize = (c: string) => (c >= ' ' && c <= '~' ? c : '?');

/** Word-wraps folded text into `count` lines, like the firmware's wrapWords(). */
export function wrapWords(src: string, count: number): { lines: string[]; used: number; truncated: boolean } {
  const lines: string[] = Array.from({ length: count }, () => '');
  let line = 0;
  let i = 0;
  let truncated = false;
  let splitting = false;
  while (i < src.length) {
    if (line === count) {
      truncated = true;
      break;
    }
    const c = src[i];
    if (c === '\n') {
      line += 1;
      splitting = false;
      i += 1;
      continue;
    }
    if (c === ' ') {
      splitting = false;
      const column = lines[line].length;
      if (column !== 0 && column < LINE_LENGTH) lines[line] += ' ';
      i += 1;
      continue;
    }
    if (splitting) {
      if (lines[line].length === LINE_LENGTH) {
        line += 1;
        continue;
      }
      lines[line] += sanitize(c);
      i += 1;
      continue;
    }
    let word = 0;
    while (word <= LINE_LENGTH && i + word < src.length && src[i + word] !== ' ' && src[i + word] !== '\n') word += 1;
    const column = lines[line].length;
    if (column + word > LINE_LENGTH) {
      if (word <= LINE_LENGTH && column !== 0) {
        if (lines[line].endsWith(' ')) lines[line] = lines[line].slice(0, -1);
        line += 1;
        continue;
      }
      if (column === LINE_LENGTH) {
        line += 1;
        continue;
      }
      splitting = true;
      lines[line] += sanitize(c);
      i += 1;
      continue;
    }
    for (let k = 0; k < word; k++) lines[line] += sanitize(src[i + k]);
    i += word;
  }
  let used: number;
  if (!truncated) used = line < count && lines[line].length !== 0 ? line + 1 : line;
  else used = count;
  if (used > count) used = count;
  return { lines, used, truncated };
}

export interface DeviceTextLayout {
  /** Each screen as the OLED shows it: 4 lines. */
  screens: string[][];
  paged: boolean;
  truncated: boolean;
  /** Characters shown as '?'. */
  unsupported: number;
  bytes: number;
}

/** The screens the glasses will show for `text` (POST /api/display). */
export function layoutDeviceText(text: string): DeviceTextLayout {
  const bytes = new TextEncoder().encode(text).length;
  const folded = foldText(text);
  const wrapped = wrapWords(folded.text, TEXT_LINES);
  const truncated = wrapped.truncated || folded.truncated;
  if (wrapped.used <= LINE_COUNT) {
    return { screens: [wrapped.lines.slice(0, LINE_COUNT)], paged: false, truncated, unsupported: folded.unsupported, bytes };
  }
  const pageCount = Math.ceil(wrapped.used / PAGE_LINES);
  const screens: string[][] = [];
  for (let p = 0; p < pageCount; p++) {
    const first = p * PAGE_LINES;
    const body = wrapped.lines.slice(first, first + PAGE_LINES);
    screens.push([...body, `      -- ${p + 1}/${pageCount} --`]);
  }
  return { screens, paged: true, truncated, unsupported: folded.unsupported, bytes };
}

/** True when the device font can draw every character of `text`. */
export function deviceCanRender(text: string): boolean {
  return foldText(text, Number.MAX_SAFE_INTEGER).unsupported === 0;
}
