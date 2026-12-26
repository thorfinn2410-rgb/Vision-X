import { describe, expect, it } from 'vitest';
import { packPage, pixelOn, wrapToWidth, OLED_HEIGHT, OLED_WIDTH, PAGE_BYTES } from './bitmap';
import { deviceCanRender, foldText, layoutDeviceText, MAX_TEXT_PAGES } from './deviceText';
import { chooseMode } from './send';

// Cases mirror the firmware's test/native/test_display_text.
describe('device text layout (firmware parity)', () => {
  const answer =
    'The photo shows a red bicycle leaning against a brick wall next to a ' +
    'green door. There is a small dog sitting on the pavement in front of it.';

  it('shows short text as an ordinary message', () => {
    const l = layoutDeviceText('Hello there, this wraps by words');
    expect(l.paged).toBe(false);
    expect(l.screens[0][0]).toBe('Hello there, this');
    expect(l.screens[0][1]).toBe('wraps by words');
  });

  it('pages long text: 3 lines plus the indicator', () => {
    const l = layoutDeviceText(answer);
    expect(l.paged).toBe(true);
    expect(l.screens).toHaveLength(3);
    expect(l.screens[0][0]).toBe('The photo shows a red');
    expect(l.screens[0][1]).toBe('bicycle leaning');
    expect(l.screens[0][3]).toBe('      -- 1/3 --');
    expect(l.screens[2][3]).toBe('      -- 3/3 --');
    for (const screen of l.screens) for (const line of screen) expect(line.length).toBeLessThanOrEqual(21);
  });

  it('splits words longer than a line and caps at 8 pages', () => {
    const l = layoutDeviceText('abcdefghijklmnopqrstuvwxyz0123456789');
    expect(l.screens[0][0]).toBe('abcdefghijklmnopqrstu');
    expect(l.screens[0][1]).toBe('vwxyz0123456789');
    const huge = Array.from({ length: 699 }, (_, i) => (i % 6 === 5 ? ' ' : 'w')).join('');
    const h = layoutDeviceText(huge);
    expect(h.truncated).toBe(true);
    expect(h.screens).toHaveLength(MAX_TEXT_PAGES);
  });

  it('folds typography and accents to ASCII', () => {
    expect(foldText('The door is on your left.').text).toBe('The door is on your left.');
    expect(foldText('It’s “ok” — café… naïve Æ').text).toBe('It\'s "ok" - cafe... naive AE');
    expect(foldText('é').text).toBe('e');
  });

  it('marks unsupported scripts honestly, one ? per character', () => {
    expect(foldText('नमस्ते').text).toBe('????');
    expect(foldText('నమస్కారం').text).toBe('?????');
    expect(foldText('\u{1F600}!').text).toBe('?!');
    expect(deviceCanRender('Café ’ok’')).toBe(true);
    expect(deviceCanRender('नमस्ते')).toBe(false);
  });

  it('chooses image pages automatically when the device font cannot draw the text', () => {
    expect(chooseMode('The door is on your left.', 'auto')).toBe('text');
    expect(chooseMode('नमस्ते, यह एक परीक्षण है।', 'auto')).toBe('image');
    expect(chooseMode('నమస్కారం', 'text')).toBe('text');
  });
});

describe('OLED bitmap pages', () => {
  function blankRgba() {
    return new Uint8ClampedArray(OLED_WIDTH * OLED_HEIGHT * 4);
  }
  function light(rgba: Uint8ClampedArray, x: number, y: number) {
    const i = (y * OLED_WIDTH + x) * 4;
    rgba[i] = rgba[i + 1] = rgba[i + 2] = 255;
    rgba[i + 3] = 255;
  }

  it('packs the SSD1306 page layout: 8 bands of 128 column bytes, bit 0 on top', () => {
    const rgba = blankRgba();
    light(rgba, 0, 0); // band 0, column 0, bit 0
    light(rgba, 5, 7); // band 0, column 5, bit 7
    light(rgba, 127, 8); // band 1, column 127, bit 0
    light(rgba, 64, 63); // band 7, column 64, bit 7
    const page = packPage(rgba);
    expect(page).toHaveLength(PAGE_BYTES);
    expect(page[0]).toBe(0x01);
    expect(page[5]).toBe(0x80);
    expect(page[128 + 127]).toBe(0x01);
    expect(page[7 * 128 + 64]).toBe(0x80);
    expect(page.reduce((n, b) => n + (b ? 1 : 0), 0)).toBe(4);
    expect(pixelOn(page, 5, 7)).toBe(true);
    expect(pixelOn(page, 5, 6)).toBe(false);
  });

  it('applies the threshold to grey pixels', () => {
    const rgba = blankRgba();
    rgba[0] = rgba[1] = rgba[2] = 100;
    expect(packPage(rgba, 110)[0]).toBe(0);
    expect(packPage(rgba, 90)[0]).toBe(1);
  });

  it('refuses pixels that are not 128 x 64', () => {
    expect(() => packPage(new Uint8ClampedArray(10))).toThrow();
  });

  it('wraps by width and never splits a grapheme cluster', () => {
    const measure = (s: string) => [...s].length * 10;
    expect(wrapToWidth('aa bb cc dd', 50, measure)).toEqual(['aa bb', 'cc dd']);
    expect(wrapToWidth('one\ntwo', 100, measure)).toEqual(['one', 'two']);
    // "क्षि" is one grapheme cluster made of 4 code points.
    const lines = wrapToWidth('क्षिक्षिक्षि', 30, (s) => Array.from(new Intl.Segmenter(undefined, { granularity: 'grapheme' }).segment(s)).length * 20);
    expect(lines).toEqual(['क्षि', 'क्षि', 'क्षि']);
  });
});
