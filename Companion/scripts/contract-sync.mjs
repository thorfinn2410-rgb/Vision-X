// Contract fixtures, firmware → Companion: copies the firmware's real
// serialized outputs (its native test writes them to
// <firmware>/test/contract/device/*.json with a MANIFEST.json) into
// test/fixtures/contract/device/, where test/contract.test.js feeds every one
// through the Companion's real parsers. It also checks the other direction:
// the firmware's copy of our display requests
// (<firmware>/test/contract/companion/display_requests.json) must equal
// test/fixtures/contract/display_requests.json.
//
//   node scripts/contract-sync.mjs --firmware ~/Documents/VisionX-ESP32           copy and report
//   node scripts/contract-sync.mjs --firmware ~/Documents/VisionX-ESP32 --check   change nothing; exit 1 on any difference
//
// It never writes into the firmware repository: a stale firmware copy of the
// display requests is reported for the firmware side to update.

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
export const DEVICE_DIR = path.join(ROOT, 'test/fixtures/contract/device');
export const DISPLAY_FILE = path.join(ROOT, 'test/fixtures/contract/display_requests.json');

/** @param {string} dir */
function jsonFiles(dir) {
  if (!fs.existsSync(dir)) return [];
  return fs
    .readdirSync(dir)
    .filter((f) => f.endsWith('.json'))
    .sort();
}

/**
 * The differences between the firmware's fixtures and ours, in both directions.
 * @param {{ firmware: string, deviceDir?: string, displayFile?: string }} o
 * @returns {{ problems: string[], added: string[], changed: string[], removed: string[], displayCopy: 'same' | 'missing' | 'different' }}
 */
export function compareContract({ firmware, deviceDir = DEVICE_DIR, displayFile = DISPLAY_FILE }) {
  const source = path.join(firmware, 'test/contract/device');
  /** @type {string[]} */
  const problems = [];
  const theirs = jsonFiles(source);
  const ours = jsonFiles(deviceDir);
  if (theirs.length === 0) problems.push(`no firmware fixtures in ${source}`);
  else if (!theirs.includes('MANIFEST.json')) problems.push(`${source} has no MANIFEST.json`);
  else {
    /** @type {unknown} */
    let manifest = null;
    try {
      manifest = JSON.parse(fs.readFileSync(path.join(source, 'MANIFEST.json'), 'utf8'));
    } catch (err) {
      problems.push(`MANIFEST.json is not JSON: ${err instanceof Error ? err.message : err}`);
    }
    if (manifest !== null) {
      if (!Array.isArray(manifest)) problems.push('MANIFEST.json is not an array');
      else {
        const listed = new Set();
        for (const e of manifest) {
          if (!e || typeof e.file !== 'string' || !['http', 'ws-event', 'ble'].includes(e.kind)) {
            problems.push(`MANIFEST.json entry without file or with an unknown kind: ${JSON.stringify(e)}`);
            continue;
          }
          listed.add(e.file);
          if (!theirs.includes(e.file)) problems.push(`MANIFEST.json lists ${e.file}, which does not exist`);
        }
        for (const f of theirs) if (f !== 'MANIFEST.json' && !listed.has(f)) problems.push(`${f} is not in MANIFEST.json`);
      }
    }
    for (const f of theirs) {
      try {
        JSON.parse(fs.readFileSync(path.join(source, f), 'utf8'));
      } catch {
        problems.push(`${f} is not valid JSON`);
      }
    }
  }
  const added = theirs.filter((f) => !ours.includes(f));
  const removed = ours.filter((f) => !theirs.includes(f));
  const changed = theirs.filter((f) => ours.includes(f) && !fs.readFileSync(path.join(source, f)).equals(fs.readFileSync(path.join(deviceDir, f))));

  const copy = path.join(firmware, 'test/contract/companion/display_requests.json');
  const displayCopy = !fs.existsSync(copy) ? 'missing' : fs.readFileSync(copy).equals(fs.readFileSync(displayFile)) ? 'same' : 'different';
  return { problems, added, changed, removed, displayCopy };
}

/** Copies the firmware's fixtures over ours (removing ours that the firmware no longer has). @param {string} firmware @param {string} [deviceDir] */
export function syncContract(firmware, deviceDir = DEVICE_DIR) {
  const r = compareContract({ firmware, deviceDir });
  if (r.problems.some((p) => p.startsWith('no firmware fixtures'))) return r;
  fs.mkdirSync(deviceDir, { recursive: true });
  const source = path.join(firmware, 'test/contract/device');
  for (const f of [...r.added, ...r.changed]) fs.copyFileSync(path.join(source, f), path.join(deviceDir, f));
  for (const f of r.removed) fs.rmSync(path.join(deviceDir, f));
  return r;
}

const isMain = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (isMain) {
  const args = process.argv.slice(2);
  const at = args.indexOf('--firmware');
  const firmware = path.resolve((at >= 0 ? args[at + 1] : null) ?? process.env.VISIONX_FIRMWARE ?? path.join(os.homedir(), 'Documents', 'VisionX-ESP32'));
  const check = args.includes('--check');
  const r = check ? compareContract({ firmware }) : syncContract(firmware);
  const rel = (/** @type {string} */ p) => path.relative(process.cwd(), p);
  for (const p of r.problems) console.log(`PROBLEM  ${p}`);
  for (const f of r.added) console.log(`${check ? 'MISSING' : 'ADDED  '}  ${rel(path.join(DEVICE_DIR, f))} (new in the firmware)`);
  for (const f of r.changed) console.log(`${check ? 'DIFFERS' : 'UPDATED'}  ${rel(path.join(DEVICE_DIR, f))}`);
  for (const f of r.removed) console.log(`${check ? 'STALE  ' : 'REMOVED'}  ${rel(path.join(DEVICE_DIR, f))} (no longer in the firmware)`);
  if (r.displayCopy !== 'same') {
    console.log(`${r.displayCopy === 'missing' ? 'MISSING' : 'DIFFERS'}  ${path.join(firmware, 'test/contract/companion/display_requests.json')}: the firmware side must copy ${rel(DISPLAY_FILE)}`);
  }
  const deviceDiffs = r.added.length + r.changed.length + r.removed.length;
  const failed = r.problems.length > 0 || r.displayCopy !== 'same' || (check && deviceDiffs > 0);
  console.log(failed ? 'contract: NOT in sync' : check ? 'contract: in sync' : `contract: synced (${deviceDiffs} file change(s))`);
  process.exit(failed ? 1 : 0);
}
