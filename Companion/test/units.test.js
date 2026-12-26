// @ts-check
// Pure units: OLED paging, AVI frame extraction, the prompt store.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';
import { buildAvi } from '../mock/avi.js';
import { AviError, extractFrames, parseAvi } from '../server/media/avi.js';
import { effectiveMedia, PromptStore, SEED_PROMPTS } from '../server/ai/prompts.js';
import { systemPrompt } from '../server/ai/prompt.js';
import {
  ANSWER_HEADING,
  LINE_LENGTH,
  MAX_DISPLAY_TEXT_BYTES,
  MAX_TOTAL_PAGES,
  MAX_WINDOW_PAGES,
  NO_ANSWER_TEXT,
  PAGE_LINES,
  SUMMARY_HEADING,
  WINDOW_PAGES,
  foldText,
  layoutAnswer,
  layoutStream,
  windowFor,
  windowPagesFor,
  wrapWords,
} from '../server/oled/text.js';

const frames = Array.from({ length: 8 }, (_, i) => new Uint8Array(readFileSync(new URL(`../mock/fixtures/frame-${i}.jpg`, import.meta.url))));
const tmp = () => fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-unit-'));

describe('OLED answer layout', () => {
  it('wraps to 21 columns, 3 lines per page, without losing words', () => {
    const answer = 'The quick brown fox jumps over the lazy dog near the riverbank while birds sing. '.repeat(20);
    const l = layoutAnswer(answer);
    for (const line of l.lines) expect(line.length).toBeLessThanOrEqual(LINE_LENGTH);
    expect(l.totalPages).toBe(Math.ceil(l.lines.length / PAGE_LINES));
    expect(l.lines.join(' ').replace(/\s+/g, ' ').trim()).toBe(answer.trim());
    expect(l.cutOnDevice).toBe(false);
    // The firmware wraps a received window again: the lines must survive that.
    for (let p = 0; p < l.totalPages; p += WINDOW_PAGES) {
      const w = windowFor(l, p);
      expect(wrapWords(w.text).map((x) => x.replace(/ +$/, ''))).toEqual(w.text.split('\n'));
    }
  });

  it('breaks words longer than a line', () => {
    const l = layoutAnswer('x'.repeat(50));
    expect(l.lines).toEqual(['x'.repeat(21), 'x'.repeat(21), 'x'.repeat(8)]);
  });

  it('windows: forward starts at the page, back ends at it, otherwise the aligned window', () => {
    const l = layoutAnswer(Array.from({ length: 300 }, (_, i) => `w${i}`).join(' '));
    const pages = l.totalPages;
    expect(pages).toBeGreaterThan(WINDOW_PAGES * 2);
    expect(windowFor(l, 7, 1)).toMatchObject({ firstPage: 7, page: 7 });
    expect(windowFor(l, 7, -1)).toMatchObject({ firstPage: 7 - (WINDOW_PAGES - 1), page: 7 });
    expect(windowFor(l, 7)).toMatchObject({ firstPage: WINDOW_PAGES, page: 7 });
    expect(windowFor(l, 1, -1).firstPage).toBe(0);
    expect(windowFor(l, 999, 1)).toMatchObject({ page: pages - 1, firstPage: pages - 1, totalPages: pages });
    expect(windowFor(l, 7, 1).text.split('\n')).toEqual(l.lines.slice(7 * 3, 13 * 3));
  });

  it('folds characters the OLED cannot draw and counts the rest', () => {
    expect(foldText('“ok” – 5 €').unsupported).toBe(0);
    expect(foldText('😀').unsupported).toBe(1);
    expect(layoutAnswer('').lines).toEqual(['(empty answer)']);
  });

  it('caps only at the firmware page limit and says so', () => {
    const huge = layoutAnswer('word '.repeat(MAX_TOTAL_PAGES * 3 * 4 + 100));
    expect(huge.totalPages).toBe(MAX_TOTAL_PAGES);
    expect(huge.cutOnDevice).toBe(true);
  });

  it('the instructions ask for the SUMMARY line and mention sampled frames, no sound and OLED characters', () => {
    const sys = systemPrompt({ images: 4, video: true, oledSafe: true });
    expect(sys).toMatch(/Start your reply with exactly one line "SUMMARY: " .* at most 120 characters, then one blank line, then the full answer/);
    expect(sys).toMatch(/still images sampled in time order/);
    expect(sys).toMatch(/never describe or guess audio/);
    expect(sys).toMatch(/each introduced by a short label/);
    expect(sys).toMatch(/basic punctuation/);
    expect(systemPrompt({})).not.toMatch(/images/);
    expect(systemPrompt({ images: 2 })).not.toMatch(/audio/);
  });
});

describe('OLED page stream (summary first)', () => {
  /** @param {{ lines: string[] }} l @param {number} p */
  const page = (l, p) => l.lines.slice(p * PAGE_LINES, (p + 1) * PAGE_LINES);

  it('"Summary" + summary pages, then "Full answer" on a new page; every line fits', () => {
    const l = layoutStream('A red bicycle leans on a brick wall.', 'The bicycle is red. '.repeat(10));
    expect(page(l, 0)).toEqual([SUMMARY_HEADING, 'A red bicycle leans', 'on a brick wall.']);
    expect(l.summaryPages).toBe(1);
    expect(page(l, 1)[0]).toBe(ANSWER_HEADING);
    expect(l.lines.every((x) => x.length <= LINE_LENGTH)).toBe(true);
    expect(l.lines.slice(1 + PAGE_LINES).join(' ')).toBe('The bicycle is red. '.repeat(10).trim());
    // A one-line summary pads its page, so the answer starts on page 2.
    const short = layoutStream('A cat.', 'It sleeps.');
    expect(short.lines).toEqual([SUMMARY_HEADING, 'A cat.', '', ANSWER_HEADING, 'It sleeps.']);
    expect(short.totalPages).toBe(2);
  });

  it('empty answer: one page "No answer received"', () => {
    expect(layoutStream('', '')).toMatchObject({ lines: [NO_ANSWER_TEXT], totalPages: 1, summaryPages: 0 });
    expect(layoutStream('x', '  \n ')).toMatchObject({ lines: [NO_ANSWER_TEXT], totalPages: 1 });
  });

  it('a word longer than a line is broken, nothing is lost', () => {
    const word = 'Donaudampfschifffahrtsgesellschaftskapitaen';
    const l = layoutStream('Long word.', word);
    const answerLines = l.lines.slice(l.summaryPages * PAGE_LINES + 1);
    expect(answerLines.join('')).toBe(word);
    expect(answerLines.every((x) => x.length <= LINE_LENGTH)).toBe(true);
  });

  it('many pages: paging works across the whole stream, to the last page', () => {
    const answer = Array.from({ length: 400 }, (_, i) => `w${i}`).join(' ');
    const l = layoutStream('Many words.', answer);
    expect(l.totalPages).toBeGreaterThan(30);
    /** @type {string[]} */
    const seen = [];
    for (let p = 0; p < l.totalPages; p += 6) {
      const w = windowFor(l, p, 1, 6);
      expect(w).toMatchObject({ firstPage: p, page: p, totalPages: l.totalPages });
      seen.push(...w.text.split('\n'));
    }
    expect(seen).toEqual(l.lines);
    expect(windowFor(l, l.totalPages - 1, 1, 6)).toMatchObject({ firstPage: l.totalPages - 1, page: l.totalPages - 1 });
    expect(windowFor(l, l.totalPages - 1, -1, 6).firstPage).toBe(l.totalPages - 6);
  });

  it('window size: displayWindowPages (v2) or 6, never above the 480-byte text limit', () => {
    expect(windowPagesFor(null)).toBe(6);
    expect(windowPagesFor(undefined)).toBe(WINDOW_PAGES);
    expect(windowPagesFor(4)).toBe(4);
    expect(windowPagesFor(9)).toBe(MAX_WINDOW_PAGES);
    expect(MAX_WINDOW_PAGES).toBe(7);
    const l = layoutStream('S.', 'word '.repeat(2000));
    expect(windowFor(l, 0, 0, 4).text.split('\n')).toHaveLength(4 * PAGE_LINES);
    const widest = windowFor(l, 3, 1, 99);
    expect(widest.text.split('\n')).toHaveLength(MAX_WINDOW_PAGES * PAGE_LINES);
    expect(Buffer.byteLength(widest.text)).toBeLessThanOrEqual(MAX_DISPLAY_TEXT_BYTES);
  });
});

describe('AVI frames', () => {
  const avi = Buffer.from(buildAvi([...frames, ...frames], { width: 160, height: 120, microsPerFrame: 125000 }));

  it('parses the firmware layout', () => {
    const v = parseAvi(avi);
    expect(v.frames).toHaveLength(16);
    expect(v).toMatchObject({ width: 160, height: 120, microsPerFrame: 125000 });
  });

  it('spreads frames evenly, first and last included, in time order', () => {
    const x = extractFrames(avi, 8);
    expect(x.durationMs).toBe(2000);
    expect(x.frames.map((f) => f.index)).toEqual([0, 2, 4, 6, 9, 11, 13, 15]);
    expect(x.frames[7].timeMs).toBe(1875);
    for (const f of x.frames) expect(f.jpeg[0] === 0xff && f.jpeg[1] === 0xd8).toBe(true);
    expect(extractFrames(avi, 1).frames.map((f) => f.index)).toEqual([0]);
    expect(extractFrames(avi, 50).frames).toHaveLength(12);
  });

  it('skips a damaged frame and rejects a damaged file', () => {
    const bad = Buffer.from(avi);
    const [start, len] = parseAvi(bad).frames[0];
    bad.fill(0, start + len - 16, start + len); // first frame loses its EOI
    const x = extractFrames(bad, 2);
    expect(x.skipped).toBe(1);
    // Damaged frames are left out before choosing: two valid frames, in time order.
    expect(x.frames.map((f) => f.index)).toEqual([1, 15]);
    expect(() => extractFrames(Buffer.from('RIFF....AVI garbage'), 4)).toThrow(AviError);
    expect(() => extractFrames(avi.subarray(0, 100), 4)).toThrow(AviError);
  });
});

describe('prompt store', () => {
  it('seeds seven prompts with Scene active and default', () => {
    const store = new PromptStore({ stateDir: tmp() });
    const l = store.list();
    expect(l.prompts.map((p) => p.id)).toEqual(['scene', 'objects', 'read-text', 'product', 'accessibility', 'video-summary', 'custom']);
    expect(SEED_PROMPTS).toHaveLength(7);
    expect(l.activeId).toBe('scene');
    expect(l.defaultId).toBe('scene');
    expect(store.active()).toMatchObject({ photos: null, video: null, frames: null });
    // Built-in media: Read Text photos only, Video Scene Summary video only, the others the global default.
    const defaults = { photos: 3, video: true, frames: 8 };
    const media = Object.fromEntries(l.prompts.map((p) => [p.id, effectiveMedia(p, defaults)]));
    expect(media['read-text']).toEqual({ photos: 3, video: false, frames: 8, source: 'profile' });
    expect(media['video-summary']).toEqual({ photos: 0, video: true, frames: 8, source: 'profile' });
    for (const id of ['scene', 'objects', 'product', 'accessibility', 'custom']) expect(media[id]).toEqual({ ...defaults, source: 'default' });
  });

  it('creates, updates, duplicates, resets, deletes and persists', () => {
    const dir = tmp();
    const store = new PromptStore({ stateDir: dir });
    const mine = store.create({ name: 'Signs', text: 'Read the sign.', photos: 1, video: false });
    expect(mine.builtIn).toBe(false);
    store.update('objects', { text: 'Changed.' });
    expect(store.reset('objects').text).toMatch(/^Identify the main object/);
    expect(() => store.reset(mine.id)).toThrow(/built-in/);
    const copy = store.duplicate('scene');
    expect(copy).toMatchObject({ name: 'General Scene Description (copy)', builtIn: false, photos: null, video: null, frames: null });
    store.setActive(mine.id);
    expect(new PromptStore({ stateDir: dir }).active().id).toBe(mine.id);
    store.remove(mine.id);
    expect(store.active().id).toBe('scene'); // falls back to the default
    expect(() => store.remove('scene')).toThrow(/default/);
    expect(() => store.create({ name: 'x', text: 'y', photos: 0, video: false })).toThrow(/at least one/);
    expect(() => store.create({ name: 'x', text: ' ' })).toThrow(/empty/);
    expect(() => store.create({ name: 'x', text: 'y', photos: 7 })).toThrow(/Photos/);
    expect(() => store.setActive('nope')).toThrow(/No such/);
  });

  it('a deleted built-in stays deleted after a restart (tombstone) until it is reset', () => {
    const dir = tmp();
    const store = new PromptStore({ stateDir: dir });
    store.remove('product');
    expect(new PromptStore({ stateDir: dir }).get('product')).toBeFalsy();
    expect(new PromptStore({ stateDir: dir }).list().deletedBuiltIns).toEqual(['product']);
    expect(new PromptStore({ stateDir: dir }).list().restorable).toEqual([{ id: 'product', name: expect.stringMatching(/\S/) }]);
    const again = new PromptStore({ stateDir: dir });
    expect(again.reset('product')).toMatchObject({ id: 'product', builtIn: true });
    expect(new PromptStore({ stateDir: dir }).list()).toMatchObject({ deletedBuiltIns: [], restorable: [] });
    expect(new PromptStore({ stateDir: dir }).get('product')).toBeTruthy();
  });

  it('validates overrides: null is the default; photos 0-6, frames 1-12; one prompt text limit', () => {
    const store = new PromptStore({ stateDir: tmp() });
    expect(store.create({ name: 'Defaults', text: 'x', photos: null, video: null, frames: null })).toMatchObject({ photos: null, video: null, frames: null });
    expect(() => store.create({ name: 'x', text: 'y', frames: 13 })).toThrow(/1-12/);
    expect(() => store.create({ name: 'x', text: 'y'.repeat(4001) })).toThrow(/4000/);
    expect(store.create({ name: 'Long', text: 'y'.repeat(4000) }).text).toHaveLength(4000);
  });

  it('migrates a 1.0 prompts.json: unchanged built-ins get the new media, edited ones keep theirs', () => {
    const dir = tmp();
    const seed = (/** @type {string} */ id, /** @type {number} */ photos, /** @type {boolean} */ video, /** @type {number} */ maxFrames, extra = {}) => ({
      ...SEED_PROMPTS.find((p) => p.id === id), builtIn: true, photos, video, maxFrames, createdAt: 1, updatedAt: 1, ...extra,
    });
    fs.writeFileSync(path.join(dir, 'prompts.json'), JSON.stringify({
      activeId: 'mine',
      defaultId: 'scene',
      prompts: [
        seed('scene', 3, true, 8),
        seed('read-text', 1, false, 8),
        seed('video-summary', 0, true, 8),
        seed('objects', 2, false, 8), // edited in 1.0
        { id: 'mine', name: 'Mine', text: 'Read it.', builtIn: false, photos: 4, video: true, maxFrames: 6, createdAt: 1, updatedAt: 1 },
      ],
    }));
    const store = new PromptStore({ stateDir: dir });
    expect(store.get('scene')).toMatchObject({ photos: null, video: null, frames: null });
    expect(store.get('read-text')).toMatchObject({ photos: null, video: false, frames: null });
    expect(store.get('video-summary')).toMatchObject({ photos: 0, video: true, frames: null });
    expect(store.get('objects')).toMatchObject({ photos: 2, video: false, frames: 8 });
    expect(store.get('mine')).toMatchObject({ photos: 4, video: true, frames: 6 });
    expect(store.active().id).toBe('mine');
    expect(store.list().prompts.map((p) => p.id)).toEqual(expect.arrayContaining(['product', 'accessibility', 'custom']));
    const saved = JSON.parse(fs.readFileSync(path.join(dir, 'prompts.json'), 'utf8'));
    expect(saved.version).toBe(2);
    expect(JSON.stringify(saved)).not.toContain('maxFrames');
  });

  it('keeps a 1.x custom prompt as the active Custom Prompt', () => {
    const store = new PromptStore({ stateDir: tmp(), legacyPrompt: 'Read the menu.', legacyDefault: 'Describe what is in front of me.' });
    expect(store.active()).toMatchObject({ id: 'custom', text: 'Read the menu.' });
    const plain = new PromptStore({ stateDir: tmp(), legacyPrompt: 'Describe what is in front of me.', legacyDefault: 'Describe what is in front of me.' });
    expect(plain.active().id).toBe('scene');
  });
});
