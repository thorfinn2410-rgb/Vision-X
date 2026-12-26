// @ts-check
// scripts/hw-acceptance.mjs against the mock device (--dry-run): every check
// passes, it stays read-only towards the glasses, and the pairing code never
// reaches the output or the report.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { afterEach, describe, expect, it } from 'vitest';
import { createMockDevice } from '../mock/mockDevice.js';
import { parseArgs, runAcceptance } from '../scripts/hw-acceptance.mjs';

/** @type {string[]} */
let dirs = [];
afterEach(() => {
  for (const d of dirs) fs.rmSync(d, { recursive: true, force: true });
  dirs = [];
});

describe('hardware acceptance script (dry run against the mock device)', () => {
  it('passes every automatic and guided check using only GET requests and the event socket', async () => {
    const device = createMockDevice();
    await device.listen();
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-hw-test-'));
    dirs.push(dir);
    const reportFile = path.join(dir, 'report.json');
    /** @type {string[]} */
    const lines = [];
    try {
      const { report, file, tempDir } = await runAcceptance(parseArgs(['--dry-run', '--guided', '--report', reportFile]), { out: (l) => lines.push(l), mockDevice: device });
      expect(file).toBe(reportFile);
      expect(report.summary).toMatchObject({ fail: 0 });
      const ids = report.checks.map((c) => c.id);
      expect(ids).toEqual(expect.arrayContaining(['resolve', 'info', 'window', 'status', 'list', 'after', 'photo', 'range', 'video', 'ws', 'double-tap', 'double-tap-file', 'hold-start', 'hold-stop', 'hold-file', 'triple-tap', 'many-taps', 'long-press', 'rotation']));
      for (const c of report.checks.filter((x) => !x.id.startsWith('oled-'))) expect(c.result, `${c.id}: ${c.detail}`).toBe('PASS');
      expect(report.checks.filter((c) => c.id.startsWith('oled-')).every((c) => c.result === 'SKIPPED')).toBe(true);

      // Read-only: GET requests only, nothing shown, captured over HTTP or paired.
      expect(device.state.requests.length).toBeGreaterThan(5);
      expect([...new Set(device.state.requests.map((r) => r.method))]).toEqual(['GET']);
      expect(device.state.displayRequests).toHaveLength(0);
      expect(device.state.pairShows).toBe(0);

      // Only its own temp files were removed (the folder is gone); the code is nowhere.
      expect(fs.existsSync(tempDir)).toBe(false);
      const text = fs.readFileSync(reportFile, 'utf8');
      expect((fs.statSync(reportFile).mode & 0o777).toString(8)).toBe('600');
      for (const where of [text, lines.join('\n')]) {
        expect(where).not.toContain(device.token);
        expect(where.replace(/[\s-]/g, '')).not.toContain(device.token);
      }
      expect(JSON.parse(text)).toMatchObject({ tool: 'visionx-hw-acceptance', dryRun: true, glasses: { deviceId: device.identity.deviceId, apiVersion: 2 } });
    } finally {
      await device.close();
    }
  });

  it('reports a photo the card holds damaged as a failure (the structure check of the library)', async () => {
    const device = createMockDevice();
    await device.listen();
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-hw-test-'));
    dirs.push(dir);
    const cut = device.photos.at(-1);
    if (!cut) throw new Error('mock without photos');
    device.photos.push({ ...cut, id: cut.id + 1, name: `IMG_${String(cut.id + 1).padStart(6, '0')}.jpg`, bytes: cut.bytes.subarray(0, cut.bytes.length >> 1) });
    try {
      const { report } = await runAcceptance(parseArgs(['--dry-run', '--report', path.join(dir, 'r.json')]), { out: () => {}, mockDevice: device });
      expect(report.checks.find((c) => c.id === 'photo')).toMatchObject({ result: 'FAIL', detail: expect.stringMatching(/structure: NoJpegEoi/) });
      expect(report.summary.fail).toBe(1);
    } finally {
      await device.close();
    }
  });

  it('the script source has no request method other than GET', () => {
    const src = fs.readFileSync(new URL('../scripts/hw-acceptance.mjs', import.meta.url), 'utf8');
    const methods = [...src.matchAll(/method:\s*'([A-Z]+)'/g)].map((m) => m[1]);
    expect(methods).toEqual(['GET']);
    expect(src).not.toMatch(/fetch\(/);
  });
});
