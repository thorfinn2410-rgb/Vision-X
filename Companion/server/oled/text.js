// @ts-check
// The OLED layout of an AI answer, computed on the gateway so the glasses
// get exactly what they can show. The rules match the firmware:
// - folded to the device's ASCII font (DisplayManager.cpp foldText());
// - word-wrapped to 21 columns as the firmware's wrapWords() does;
// - 3 lines per page, sent in windows of the device's displayWindowPages
//   (protocol v2), else 6 pages (firmware 1.4.0 answer windows: POST
//   /api/display with answerId, firstPage, totalPages and page), and never
//   more than fits the 480-byte text limit (7 pages).
// An AI answer is one page stream: a "Summary" heading and the summary,
// then a "Full answer" heading (on a new page) and the full answer.
// Lines are sent pre-wrapped and joined with "\n", and the firmware's
// wrapWords() keeps such lines unchanged. src/oled/deviceText.ts is the
// website's copy of the same rules.

export const LINE_LENGTH = 21;
export const PAGE_LINES = 3;
export const WINDOW_PAGES = 6;
export const MAX_DISPLAY_TEXT_BYTES = 480; // firmware POST /api/display text limit
// A page is at most 3 lines of 21 ASCII characters plus newlines (66 bytes).
export const MAX_WINDOW_PAGES = Math.floor((MAX_DISPLAY_TEXT_BYTES + 1) / (PAGE_LINES * (LINE_LENGTH + 1)));
export const SUMMARY_HEADING = 'Summary';
export const ANSWER_HEADING = 'Full answer';
export const NO_ANSWER_TEXT = 'No answer received';
export const MAX_TOTAL_PAGES = 2000; // firmware kApiMaxAnswerPages

// ASCII stand-ins for characters the font lacks (kFolds in the firmware).
const FOLDS = /** @type {Record<number, string>} */ ({
  0x00a0: ' ', 0x00a1: '!', 0x00a9: '(c)', 0x00ab: '"', 0x00ae: '(R)', 0x00b0: 'deg', 0x00b7: '.', 0x00bb: '"',
  0x00bf: '?', 0x00c6: 'AE', 0x00c7: 'C', 0x00d0: 'D', 0x00d1: 'N', 0x00d7: 'x', 0x00d8: 'O', 0x00dd: 'Y',
  0x00de: 'Th', 0x00df: 'ss', 0x00e6: 'ae', 0x00e7: 'c', 0x00f0: 'd', 0x00f1: 'n', 0x00f7: '/', 0x00f8: 'o',
  0x00fd: 'y', 0x00fe: 'th', 0x00ff: 'y', 0x2010: '-', 0x2011: '-', 0x2012: '-', 0x2013: '-', 0x2014: '-',
  0x2015: '-', 0x2018: "'", 0x2019: "'", 0x201a: "'", 0x201b: "'", 0x201c: '"', 0x201d: '"', 0x201e: '"',
  0x2022: '*', 0x2026: '...', 0x2032: "'", 0x2033: '"', 0x20ac: 'EUR', 0x20b9: 'Rs', 0x2122: 'TM', 0x2212: '-',
});

// Base letters for U+00C0-U+00FF ('\0' = see FOLDS).
const LATIN1_BASE = 'AAAAAA\0CEEEEIIII\0NOOOOO\0\0UUUUY\0\0aaaaaa\0ceeeeiiii\0nooooo\0\0uuuuy\0y';

/** @param {number} cp */
function isCombiningMark(cp) {
  return (
    (cp >= 0x0300 && cp <= 0x036f) ||
    (cp >= 0x0900 && cp <= 0x0903) || (cp >= 0x093a && cp <= 0x094f) ||
    (cp >= 0x0951 && cp <= 0x0957) || (cp >= 0x0962 && cp <= 0x0963) ||
    (cp >= 0x0c00 && cp <= 0x0c04) || (cp >= 0x0c3c && cp <= 0x0c56) ||
    (cp >= 0x0c62 && cp <= 0x0c63) ||
    cp === 0x200c || cp === 0x200d || cp === 0xfe0f
  );
}

/**
 * Folds text to the device's ASCII, like DisplayManager::foldText(), with no
 * length limit (the gateway pages the result). Characters the font cannot
 * draw become '?' and are counted.
 * @param {string} input
 */
export function foldText(input) {
  let out = '';
  let unsupported = 0;
  for (const ch of input) {
    const cp = ch.codePointAt(0) ?? 0;
    if (cp < 0x80) {
      if (ch === '\n' || (cp >= 0x20 && cp <= 0x7e)) out += ch;
      else if (ch === '\t') out += ' ';
      else if (ch !== '\r') {
        out += '?';
        unsupported += 1;
      }
    } else if (isCombiningMark(cp)) {
      /* dropped, as on the device */
    } else if (FOLDS[cp] !== undefined) {
      out += FOLDS[cp];
    } else if (cp >= 0xc0 && cp <= 0xff && LATIN1_BASE[cp - 0xc0] !== '\0') {
      out += LATIN1_BASE[cp - 0xc0];
    } else {
      out += '?';
      unsupported += 1;
    }
  }
  return { text: out, unsupported };
}

/** @param {string} c */
const sanitize = (c) => (c >= ' ' && c <= '~' ? c : '?');

/**
 * Word-wraps folded text into lines of at most LINE_LENGTH with the rules of
 * the firmware's wrapWords() (a word longer than a line is split), but with
 * no line limit.
 * @param {string} src
 * @returns {string[]}
 */
export function wrapWords(src) {
  /** @type {string[]} */
  const lines = [''];
  let line = 0;
  let i = 0;
  let splitting = false;
  const next = () => {
    line += 1;
    if (lines.length <= line) lines.push('');
  };
  while (i < src.length) {
    const c = src[i];
    if (c === '\n') {
      next();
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
        next();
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
        next();
        continue;
      }
      if (column === LINE_LENGTH) {
        next();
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
  return lines;
}

/**
 * The whole answer as OLED lines: folded and wrapped, with trailing spaces
 * removed and empty lines dropped (a page has only 3 lines). Nothing is
 * shortened unless the answer needs more than MAX_TOTAL_PAGES pages
 * (cutOnDevice); the job always keeps the full text.
 * @param {string} answer
 */
export function layoutAnswer(answer) {
  const folded = foldText(answer);
  const lines = wrapWords(folded.text)
    .map((l) => l.replace(/ +$/, ''))
    .filter((l) => l.length > 0);
  if (lines.length === 0) lines.push('(empty answer)');
  const allPages = Math.ceil(lines.length / PAGE_LINES);
  const totalPages = Math.min(allPages, MAX_TOTAL_PAGES);
  return { lines: lines.slice(0, totalPages * PAGE_LINES), totalPages, unsupported: folded.unsupported, cutOnDevice: allPages > totalPages };
}

/**
 * The summary and the full answer as one page stream, each under its
 * heading; the full answer starts on a new page. An empty answer is
 * "No answer received".
 * @param {string} summary @param {string} answer
 */
export function layoutStream(summary, answer) {
  if (!answer.trim()) {
    return { lines: [NO_ANSWER_TEXT], totalPages: 1, summaryPages: 0, unsupported: 0, cutOnDevice: false };
  }
  const part = (/** @type {string} */ text) => {
    const folded = foldText(text);
    return {
      lines: wrapWords(folded.text)
        .map((l) => l.replace(/ +$/, ''))
        .filter((l) => l.length > 0),
      unsupported: folded.unsupported,
    };
  };
  const s = part(summary);
  const a = part(answer);
  const head = [SUMMARY_HEADING, ...s.lines];
  while (head.length % PAGE_LINES !== 0) head.push('');
  const lines = [...head, ANSWER_HEADING, ...a.lines];
  const allPages = Math.ceil(lines.length / PAGE_LINES);
  const totalPages = Math.min(allPages, MAX_TOTAL_PAGES);
  return {
    lines: lines.slice(0, totalPages * PAGE_LINES),
    totalPages,
    summaryPages: head.length / PAGE_LINES,
    unsupported: s.unsupported + a.unsupported,
    cutOnDevice: allPages > totalPages,
  };
}

/** Pages per window: the device's displayWindowPages (v2) or 6, within the text limit. @param {number | null | undefined} devicePages */
export function windowPagesFor(devicePages) {
  const n = Number.isInteger(devicePages) && /** @type {number} */ (devicePages) > 0 ? /** @type {number} */ (devicePages) : WINDOW_PAGES;
  return Math.min(n, MAX_WINDOW_PAGES);
}

/**
 * The window to send for `page` (0-based), up to `windowPages` pages:
 * - scrolling back (direction -1): it ends at `page`;
 * - scrolling forward (+1): it starts there;
 * - otherwise: the window boundary that holds `page`.
 * @param {{ lines: string[], totalPages: number }} layout
 * @param {number} page
 * @param {number} [direction]
 * @param {number} [windowPages]
 */
export function windowFor(layout, page, direction = 0, windowPages = WINDOW_PAGES) {
  const size = windowPagesFor(windowPages);
  const p = Math.max(0, Math.min(layout.totalPages - 1, Math.trunc(page)));
  let first = direction < 0 ? p - (size - 1) : direction > 0 ? p : Math.floor(p / size) * size;
  first = Math.max(0, Math.min(first, layout.totalPages - 1));
  const end = Math.min(layout.totalPages, first + size); // exclusive
  const text = layout.lines.slice(first * PAGE_LINES, end * PAGE_LINES).join('\n');
  return { text, firstPage: first, page: p, totalPages: layout.totalPages };
}
