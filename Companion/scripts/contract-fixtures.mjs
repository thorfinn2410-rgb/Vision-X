// Contract fixtures, Companion → firmware: the exact POST /api/display bodies
// the gateway sends to the glasses, generated from the real OLED layout
// (server/oled/text.js) and the job delivery path's own body builders
// (server/ai/jobs.js: answerLayout, firstWindow, requestedWindow,
// answerDisplayMs, windowBody, noteBody). Nothing here is hand-written: a
// change in the layout or the delivery path changes the output, and
// test/contract.test.js fails until the file is regenerated (and the
// firmware's copy in test/contract/companion/ is updated with it).
//
//   node scripts/contract-fixtures.mjs           write test/fixtures/contract/display_requests.json
//   node scripts/contract-fixtures.mjs --check   exit 1 when the committed file differs
//
// Format: [{ name, body, expect: { pages, lines } }]
// - body: the JSON the gateway POSTs to /api/display.
// - expect.lines: the display lines. An answer window is pre-wrapped, so its
//   lines are body.text split on "\n" (blank lines included: they pad the
//   summary to a whole page). A short note is plain text that the firmware
//   wraps itself; its lines are the firmware's word wrap of it (the
//   gateway's wrapWords(), which follows DisplayManager's rules).
// - expect.pages: the OLED pages this request shows (3 lines per page).

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { DEFAULT_SETTINGS } from '../server/background/store.js';
import { ALREADY_ANALYSING, answerDisplayMs, answerLayout, firstWindow, noteBody, oledError, requestedWindow, windowBody } from '../server/ai/jobs.js';
import { LINE_LENGTH, MAX_DISPLAY_TEXT_BYTES, PAGE_LINES, foldText, windowPagesFor, wrapWords } from '../server/oled/text.js';

export const FIXTURE = fileURLToPath(new URL('../test/fixtures/contract/display_requests.json', import.meta.url));

/** Firmware 1.5.0 GET /api/info `displayWindowPages` (docs/PROTOCOL.md): the window size the gateway uses with v2 glasses. */
export const DEVICE_WINDOW_PAGES = 7;

const BASE_MS = DEFAULT_SETTINGS.displayMs;

/** Deterministic long text: numbered sentences of ordinary words. @param {number} n */
function sentences(n) {
  const words = ['the', 'red', 'bicycle', 'leans', 'against', 'a', 'brick', 'wall', 'near', 'green', 'door', 'while', 'small', 'dog', 'waits'];
  const out = [];
  for (let i = 0; i < n; i++) {
    const len = 6 + (i % 5);
    const s = Array.from({ length: len }, (_, k) => words[(i * 3 + k) % words.length]).join(' ');
    out.push(`${i + 1}. ${s[0].toUpperCase()}${s.slice(1)}.`);
  }
  return out.join(' ');
}

/** @param {{ text: string, firstPage: number, totalPages: number }} w @param {number} windowPages */
function windowPagesShown(w, windowPages) {
  return Math.min(w.totalPages, w.firstPage + windowPagesFor(windowPages)) - w.firstPage;
}

/**
 * One answer window as the delivery path builds it.
 * @param {string} name @param {{ summary: string | null, answer: string }} job
 * @param {{ answerId: number, requestId: number | null, page?: number, direction?: number }} opts
 */
function answerCase(name, job, opts) {
  const layout = answerLayout(job);
  const w = opts.page === undefined ? firstWindow(layout, DEVICE_WINDOW_PAGES) : requestedWindow(layout, opts.page, opts.direction ?? 1, DEVICE_WINDOW_PAGES);
  const body = windowBody(opts.answerId, w, answerDisplayMs(BASE_MS, layout.totalPages), opts.requestId);
  const lines = body.text.split('\n');
  const pages = windowPagesShown(w, DEVICE_WINDOW_PAGES);
  check(name, Math.ceil(lines.length / PAGE_LINES) === pages, 'pages do not match the lines');
  check(name, lines.every((l) => l.length <= LINE_LENGTH && /^[\x20-\x7e]*$/.test(l)), 'a line is too long or not printable ASCII');
  check(name, Buffer.byteLength(body.text) <= MAX_DISPLAY_TEXT_BYTES, 'text over the firmware limit');
  return { name, body, expect: { pages, lines } };
}

/** A short note as the delivery path builds it. @param {string} name @param {string} text @param {number | null} requestId */
function noteCase(name, text, requestId) {
  const body = noteBody(text, requestId);
  const lines = wrapWords(foldText(body.text).text)
    .map((l) => l.replace(/ +$/, ''))
    .filter((l) => l.length > 0);
  return { name, body, expect: { pages: Math.ceil(lines.length / PAGE_LINES), lines } };
}

/** @param {string} name @param {boolean} ok @param {string} why */
function check(name, ok, why) {
  if (!ok) throw new Error(`contract fixture ${name}: ${why}`);
}

/** The cases, in a fixed order. */
export function displayRequestCases() {
  const long = { summary: 'A red bicycle leans against a brick wall by a green door.', answer: sentences(40) };
  const longLayout = answerLayout(long);
  check('long-answer', longLayout.totalPages >= 3 * DEVICE_WINDOW_PAGES, `only ${longLayout.totalPages} pages`);
  const last = longLayout.totalPages - 1;
  const full = 'abcdefghij klmnopqrst';
  const exact = { summary: `${full} ${full}`, answer: Array.from({ length: 17 }, () => full).join(' ') };
  const exactLayout = answerLayout(exact);
  check('full-window', exactLayout.totalPages === DEVICE_WINDOW_PAGES, `${exactLayout.totalPages} pages, not ${DEVICE_WINDOW_PAGES}`);

  return [
    answerCase('summary-padded-then-answer', { summary: 'A cup of coffee.', answer: 'A white cup of black coffee stands on a wooden table.' }, { answerId: 1, requestId: 7 }),
    answerCase('website-job-no-request-id', { summary: 'A desk with a laptop.', answer: 'A desk with a laptop and a mug.' }, { answerId: 2, requestId: null }),
    answerCase('long-answer-first-window', long, { answerId: 3, requestId: 8 }),
    answerCase('long-answer-middle-window', long, { answerId: 3, requestId: 8, page: DEVICE_WINDOW_PAGES, direction: 1 }),
    answerCase('long-answer-last-window', long, { answerId: 3, requestId: 8, page: last - 2, direction: 1 }),
    answerCase('long-answer-last-page', long, { answerId: 3, requestId: 8, page: last, direction: 1 }),
    answerCase('long-answer-scroll-back', long, { answerId: 3, requestId: 8, page: DEVICE_WINDOW_PAGES + 2, direction: -1 }),
    answerCase('word-longer-than-a-line', { summary: 'A long word.', answer: 'It reads Supercalifragilisticexpialidocious-and-even-longer on the sign.' }, { answerId: 4, requestId: 9 }),
    answerCase('non-ascii-folded', { summary: 'Café crème – 2,50 €.', answer: '“Naïve” façade: São Paulo, 25°C… Ünïcödé ß Æ. नमस्ते 😀 end.' }, { answerId: 5, requestId: 10 }),
    answerCase('exactly-full-7-page-window', exact, { answerId: 6, requestId: 11 }),
    noteCase('already-analysing', ALREADY_ANALYSING, 12),
    noteCase('no-answer-received', oledError('AiEmpty'), 13),
    noteCase('error-key-rejected', oledError('AiAuthFailed'), 14),
    noteCase('error-wrapping-to-two-lines', oledError('AiNotConfigured'), 15),
  ];
}

/** The file content (stable formatting). */
export function displayRequestsJson() {
  return `${JSON.stringify(displayRequestCases(), null, 2)}\n`;
}

const isMain = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (isMain) {
  const want = displayRequestsJson();
  if (process.argv.includes('--check')) {
    const have = fs.existsSync(FIXTURE) ? fs.readFileSync(FIXTURE, 'utf8') : '';
    if (have !== want) {
      console.error(`${path.relative(process.cwd(), FIXTURE)} is out of date: run node scripts/contract-fixtures.mjs`);
      process.exit(1);
    }
    console.log(`${path.relative(process.cwd(), FIXTURE)} is up to date`);
  } else {
    fs.mkdirSync(path.dirname(FIXTURE), { recursive: true });
    fs.writeFileSync(FIXTURE, want);
    console.log(`wrote ${path.relative(process.cwd(), FIXTURE)} (${displayRequestCases().length} cases)`);
  }
}
