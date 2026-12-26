// Browser end-to-end check of the built website against the MOCK device.
// Not a hardware test: the mock device stands in for the firmware's HTTP API,
// and nothing here uses Bluetooth or a real AI key. AI requests go to the FAKE
// Gemini API (scripts/fake-gemini.mjs) on 127.0.0.1 (VISIONX_TEST_PROVIDER_URL);
// keys are kept in the 0600 file of a temporary state folder, never in the
// Keychain.
//
//   npm run build && npx playwright install chromium-headless-shell webkit && npm run e2e
//
// Starts its own mock device (port 18090) and website server (port 18000).
// Set E2E_SHOTS=<folder> to save screenshots (Playwright then injects a
// style element for the caret, which WebKit reports as a CSP violation).

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { chromium, webkit } from 'playwright';
import { lanAddresses } from '../server/access.js';
import { FAKE_ANSWER, FAKE_KEY, FAKE_SUMMARY, startFakeGemini } from './fake-gemini.mjs';

const WEB_PORT = 18000;
const MOCK_PORT = 18090;
const PROVIDER_PORT = 18070;
const BASE = `http://127.0.0.1:${WEB_PORT}`;
const CODE = 'ABCD-2345-EFGH-6789-JKLM-NPQR';
const SHOTS = process.env.E2E_SHOTS ? `${process.env.E2E_SHOTS.replace(/\/$/, '')}/` : null;
const OUT = SHOTS ?? '';
const MOCK = `http://127.0.0.1:${MOCK_PORT}`;
// LAN mode: the phone checks open the site the way a phone would, via this
// computer's private address (when it has one).
const LAN_IP = lanAddresses()[0] ?? null;
const PHONE_BASE = LAN_IP ? `http://${LAN_IP}:${WEB_PORT}` : BASE;
const STATE_DIR = fs.mkdtempSync(path.join(os.tmpdir(), 'visionx-e2e-'));
const CSRF = { 'X-VisionX-Request': '1', 'Content-Type': 'application/json' };

// The fake Gemini API: model lookup and generateContent, documented formats.
const gemini = await startFakeGemini({ port: PROVIDER_PORT });


const children = [
  spawn(process.execPath, ['mock/mockDevice.js'], { env: { ...process.env, MOCK_PORT: String(MOCK_PORT), MOCK_CONTROL: '1' }, stdio: 'ignore' }),
  spawn(process.execPath, ['server/index.js'], {
    env: {
      ...process.env,
      PORT: String(WEB_PORT),
      HOST: '',
      VISIONX_ACCESS: 'lan',
      VISIONX_HTTPS: '0',
      VISIONX_STATE_DIR: STATE_DIR,
      // Never a real media library, even if the shell sets one.
      VISIONX_LIBRARY_DIR: path.join(STATE_DIR, 'Media'),
      VISIONX_ALLOW_LOOPBACK_DEVICE: '1',
      ANTHROPIC_API_KEY: '',
      VISIONX_CREDENTIAL_STORE: 'file',
      VISIONX_TEST_PROVIDER_URL: `http://127.0.0.1:${PROVIDER_PORT}`,
    },
    stdio: 'ignore',
  }),
];
process.on('exit', () => {
  children.forEach((c) => c.kill());
  try {
    // The gateway may still be finishing a library write after the kill.
    fs.rmSync(STATE_DIR, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 });
  } catch {
    console.warn(`(test state folder left behind: ${STATE_DIR})`);
  }
});
for (let i = 0; i < 50; i++) {
  const ok = await fetch(`${BASE}/gateway/state`).then((r) => r.ok, () => false);
  if (ok) break;
  await new Promise((r) => setTimeout(r, 200));
}

const results = [];
const shot = async (target, opts) => {
  if (SHOTS) await target.screenshot(opts);
};
const shown = (loc, timeout = 8000) => loc.first().waitFor({ timeout }).then(() => true, () => false);
const check = (name, ok, detail = '') => {
  results.push({ name, ok, detail });
  console.log(`${ok ? 'PASS' : 'FAIL'}  ${name}${detail ? `  (${detail})` : ''}`);
};

const SECTIONS = ['Overview', 'Media Library', 'Prompt Studio', 'Connection & AI Settings', 'AI History'];
const mockState = async () => (await fetch(`${MOCK}/__mock/state`)).json();
const selectedTab = (p) => p.getByRole('tab', { selected: true }).textContent();

/** The answer the mock glasses last received, once it carries a new answer id. */
async function nextAnswer(previousRequests) {
  let last = null;
  for (let i = 0; i < 40; i++) {
    const s = await mockState();
    last = s.lastDisplay;
    if (s.displayRequests > previousRequests && last?.answerId) return last;
    await new Promise((r) => setTimeout(r, 250));
  }
  return last;
}
const summaryFirst = (d) =>
  typeof d?.text === 'string' && d.text.startsWith('Summary\nA red bicycle against\na brick wall.\nFull answer\nA red bicycle leans') && Number.isInteger(d?.answerId) && d.totalPages === 3;

async function run(engine, label) {
  console.log(`\n=== ${label} ===`);
  // Fresh gateway state for each engine.
  await fetch(`${BASE}/gateway/disconnect`, { method: 'POST' });
  const browser = await engine.launch();
  const page = await browser.newPage({ viewport: { width: 1280, height: 860 } });
  const problems = [];
  page.on('console', (m) => {
    if (m.type() === 'error') problems.push(m.text());
  });
  page.on('pageerror', (e) => problems.push(String(e)));
  const violations = [];
  page.on('console', (m) => {
    if (m.text().startsWith('CSPV ')) violations.push(m.text().slice(5));
  });
  await page.addInitScript(() =>
    document.addEventListener('securitypolicyviolation', (e) => console.log(`CSPV ${e.violatedDirective} ${e.sourceFile}:${e.lineNumber}`)),
  );

  await page.goto(BASE);
  await page.getByRole('tab', { name: 'Overview' }).waitFor();
  const tabs = await page.getByRole('tab').allTextContents();
  check(`${label}: five sections`, JSON.stringify(tabs) === JSON.stringify(SECTIONS), tabs.join(' | '));
  check(`${label}: wide screen uses the sidebar`, (await page.getByRole('tablist').getAttribute('aria-orientation')) === 'vertical');

  // Old links open the matching new section (and the hash becomes the new one).
  for (const [hash, section, canonical, panel] of [
    ['camera', 'Overview', 'overview', 'Quick capture'],
    ['display', 'Connection & AI Settings', 'settings', 'OLED test'],
    ['diagnostics', 'Connection & AI Settings', 'settings', 'Diagnostics'],
    ['library', 'Media Library', 'media', 'Media Library'],
    ['jobs', 'AI History', 'history', 'AI History'],
  ]) {
    await page.goto(`${BASE}/#${hash}`);
    await page.getByRole('region', { name: panel }).first().waitFor({ timeout: 5000 }).catch(() => {});
    const now = await selectedTab(page);
    const h = await page.evaluate(() => location.hash);
    check(`${label}: old link #${hash} opens ${section}`, now === section && h === `#${canonical}` && (await page.getByRole('region', { name: panel }).first().isVisible()), `${now} ${h}`);
  }

  // Pairing in Connection & AI Settings: the glasses show the code on request (POST /gateway/pair/request).
  await page.goto(`${BASE}/#overview`);
  await page.getByRole('button', { name: 'Connect the glasses' }).click();
  const pairing = page.getByRole('region', { name: 'Pairing' });
  await pairing.getByLabel('Glasses address').fill(`127.0.0.1:${MOCK_PORT}`);
  await pairing.getByRole('button', { name: 'Connect', exact: true }).click();
  await pairing.getByLabel('Pairing code').waitFor();
  const shows = (await mockState()).pairShows;
  await pairing.getByRole('button', { name: 'Show code on glasses' }).click();
  const showing = await shown(pairing.getByText(/The glasses show the pairing code on the OLED now/), 5000);
  check(`${label}: "Show code on glasses" asks the glasses (202)`, showing && (await mockState()).pairShows === shows + 1);
  await pairing.getByRole('button', { name: 'Show code on glasses' }).click();
  const waiting = pairing.getByRole('button', { name: /Show code on glasses \(in \d+ s\)/ });
  check(`${label}: a second request waits out Retry-After (429)`, (await shown(waiting, 5000)) && (await waiting.isDisabled()) && (await mockState()).pairShows === shows + 1);
  await pairing.getByLabel('Pairing code').fill('wrongwrongwrongwrongwron'.toUpperCase().replace(/[01IO]/g, 'X'));
  await pairing.getByRole('button', { name: 'Pair', exact: true }).click();
  check(`${label}: wrong code rejected`, await shown(page.getByText('The pairing code was not accepted.'), 5000));
  await pairing.getByLabel('Pairing code').fill(CODE);
  await pairing.getByRole('button', { name: 'Pair', exact: true }).click();
  await page.locator('.pill-text', { hasText: 'Connected' }).waitFor({ timeout: 8000 });
  check(`${label}: paired, remembered on this computer`, await shown(pairing.getByText(/Yes, for 127\.0\.0\.1/), 8000));
  const hasCode = await page.evaluate(() => [location.href, localStorage.length ? JSON.stringify({ ...localStorage }) : ''].join(' '));
  check(`${label}: code not in URL or localStorage`, !hasCode.includes('ABCD2345'), hasCode);
  check(`${label}: settings show the glasses' Wi-Fi`, await shown(page.getByRole('region', { name: 'Glasses Wi-Fi' }).getByText('Saved networks'), 8000));
  const diag = page.getByRole('region', { name: 'Diagnostics' });
  check(`${label}: diagnostics from the glasses' /api/status`, (await shown(diag.getByText(/ free/), 5000)) && (await shown(diag.getByText(/stalls? over \d+ ms/), 2000)) && (await shown(page.getByRole('region', { name: 'Device counters' }), 2000)));
  await shot(page, { path: `${OUT}${label}-settings.png`, fullPage: true, caret: 'initial' });

  // Overview: separate status rows, the glasses, quick capture.
  await page.getByRole('tab', { name: 'Overview' }).click();
  check(`${label}: overview live events`, await shown(page.locator('.field', { hasText: 'Live events on' }), 8000));
  const rows = await page.getByRole('list', { name: 'Status of each part' }).locator('[data-row]').evaluateAll((els) => els.map((e) => e.getAttribute('data-row')));
  check(`${label}: separate status rows`, ['device', 'sync', 'internet', 'provider', 'auth', 'job'].every((r) => rows.includes(r)), rows.join(','));
  await page.getByRole('button', { name: 'Capture photo' }).click();
  check(`${label}: capture confirmed by device`, await shown(page.getByText(/Saved IMG_\d+\.jpg/).first(), 8000));
  await shot(page, { path: `${OUT}${label}-overview.png`, fullPage: true, caret: 'initial' });

  // Media Library: the gateway's copy of the card, small lazy thumbnails.
  check(`${label}: remember pairing is on by default`, fs.existsSync(path.join(STATE_DIR, 'credential.json')));
  await page.getByRole('tab', { name: 'Media Library' }).click();
  await page.locator('.library-grid .thumb img').nth(2).waitFor({ timeout: 15000 }).catch(() => {});
  await page.waitForTimeout(800);
  const thumbs = await page.$$eval('.library-grid .thumb img', (imgs) => imgs.map((i) => ({ w: i.naturalWidth, lazy: i.loading === 'lazy', src: i.getAttribute('src') ?? '' })));
  check(
    `${label}: library tiles are lazy thumbnails, decoded`,
    thumbs.length >= 3 && thumbs.every((t) => t.w > 0 && t.w <= 256 && t.lazy && t.src.endsWith('/thumb')),
    `${thumbs.length} images, widths ${thumbs.map((t) => t.w).join(',')}`,
  );
  await page.getByRole('button', { name: /^Open IMG_/ }).first().click();
  check(`${label}: library photo viewer with metadata`, (await shown(page.locator('dialog img.viewer-image'), 5000)) && (await shown(page.locator('dialog').getByText('CRC-32'), 2000)));
  await shot(page, { path: `${OUT}${label}-viewer.png` });
  await page.keyboard.press('Escape');
  await page.getByRole('button', { name: /^Open VID_/ }).first().click();
  await page.locator('dialog img.viewer-image').waitFor({ timeout: 8000 });
  await page.getByRole('button', { name: 'Play frames' }).click();
  await page.waitForTimeout(1200);
  const frameText = await page.locator('dialog').getByText(/^Frame \d+ of \d+/).textContent().catch(() => '');
  const frameW = await page.$eval('dialog img.viewer-image', (i) => i.naturalWidth);
  check(`${label}: video frames from the gateway play`, frameW > 0 && /^Frame ([2-9]|1\d) of 12/.test(frameText ?? ''), frameText ?? '');
  await shot(page, { path: `${OUT}${label}-video.png` });
  await page.keyboard.press('Escape');
  const lib = await (await fetch(`${BASE}/library/status`)).json();
  check(`${label}: the gateway library holds the card's files`, lib.photos >= 3 && lib.videos >= 1 && lib.failed === 0, JSON.stringify({ photos: lib.photos, videos: lib.videos, failed: lib.failed }));

  // OLED test (Connection & AI Settings)
  await page.getByRole('tab', { name: 'Connection & AI Settings' }).click();
  const oled = page.getByRole('region', { name: 'OLED test' });
  await oled.getByLabel('Text').fill('The photo shows a red bicycle leaning against a brick wall next to a green door. There is a small dog sitting on the pavement in front of it.');
  const screens = await oled.locator('.oled-text').count();
  const indicator = await oled.locator('.oled-text').first().textContent();
  check(`${label}: device-font preview pages (firmware layout)`, screens === 3 && indicator.includes('-- 1/3 --'), `${screens} screens`);
  await oled.getByRole('button', { name: 'Send to OLED' }).click();
  check(`${label}: text sent, device confirmed`, await shown(oled.getByText(/accepted the text/), 5000));
  await oled.getByLabel('Text').fill('नमस्ते, यह एक परीक्षण है। నమస్కారం, ఇది ఒక పరీక్ష.');
  await oled.locator('.oled-frame canvas').first().waitFor({ timeout: 5000 });
  const lit = await oled.locator('.oled-frame canvas').first().evaluate((c) => {
    const d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data;
    let n = 0;
    for (let i = 0; i < d.length; i += 4) if (d[i + 1] > 150) n++;
    return n;
  });
  check(`${label}: Hindi/Telugu rendered to image pages`, lit > 500, `${lit} lit preview pixels`);
  await shot(oled.locator('.oled-pages').first(), { path: `${OUT}${label}-oled-indic.png` });
  await oled.getByRole('button', { name: 'Send to OLED' }).click();
  check(`${label}: bitmap upload accepted by device`, await shown(oled.getByText(/accepted \d+ image page/), 5000));

  // Prompt Studio without a key, then the AI flow with the fake key.
  await page.getByRole('tab', { name: 'Prompt Studio' }).click();
  check(`${label}: missing AI key shown`, await shown(page.locator('.provider-line', { hasText: 'no API key' }), 5000));
  check(`${label}: Run disabled without key`, await page.getByRole('button', { name: 'Run with Google Gemini' }).isDisabled());
  check(`${label}: seven built-in prompts`, (await page.getByRole('list', { name: 'Prompt profiles' }).getByRole('listitem').count()) >= 7);
  await aiFlow(page, label);

  // Video record + stop
  await page.getByRole('tab', { name: 'Overview' }).click();
  await page.getByRole('button', { name: 'Start video' }).click();
  await page.getByText(/Recording for up to/).waitFor({ timeout: 8000 });
  await page.waitForTimeout(1500);
  await page.getByRole('button', { name: 'Stop video' }).click();
  check(`${label}: video start/stop, VIDEO_COMPLETE event shown`, await shown(page.getByText(/Saved VID_\d+\.avi/), 8000));

  // Reload: same tab stays paired (sessionStorage), resyncs.
  await page.reload();
  const reloaded = await shown(page.locator('.pill-text', { hasText: 'Connected' }), 10000);
  check(`${label}: reload stays paired in this tab`, reloaded, reloaded ? '' : `${await page.locator('.pill-text').first().textContent()} · ${await page.evaluate(() => location.hash + ' ' + (sessionStorage.getItem('visionx.pairing') ? 'code kept' : 'no code'))}`);

  // Mobile: the whole workflow at phone size, opened via the LAN address.
  const mobile = await browser.newPage({ viewport: { width: 390, height: 844 }, isMobile: label === 'chromium', hasTouch: true });
  await mobile.goto(PHONE_BASE);
  await mobile.getByRole('button', { name: /^(Pair|Connect) the glasses$/ }).tap({ timeout: 8000 });
  await mobile.getByLabel('Pairing code').waitFor({ timeout: 8000 });
  const inputSize = await mobile.getByLabel('Pairing code').first().evaluate((el) => parseFloat(getComputedStyle(el).fontSize));
  check(`${label}: mobile inputs are 16px (no iOS zoom on focus)`, inputSize >= 16, `${inputSize}px`);
  await mobile.getByLabel('Pairing code').fill(CODE);
  await mobile.getByRole('button', { name: 'Pair', exact: true }).tap();
  check(`${label}: mobile pairs via ${LAN_IP ? 'the LAN address' : 'localhost (no LAN address)'}`, await shown(mobile.locator('.pill-text', { hasText: 'Connected' }), 8000));
  check(`${label}: phone size uses the tab strip`, (await mobile.getByRole('tablist').getAttribute('aria-orientation')) === 'horizontal');
  const qr = await shown(mobile.locator('.qr img'), 5000);
  const qrUrl = qr ? await mobile.locator('.qr .mono').first().textContent() : '';
  check(`${label}: QR code for the phone URL`, !LAN_IP || (qr && qrUrl === `${PHONE_BASE}/`), qrUrl ?? '');
  const phoneOled = mobile.getByRole('region', { name: 'OLED test' });
  await phoneOled.getByLabel('Text').fill('Hello from the phone');
  await phoneOled.getByRole('button', { name: 'Send to OLED' }).tap();
  check(`${label}: mobile OLED text`, await shown(phoneOled.getByText(/accepted the text/), 5000));
  await phoneOled.getByLabel('Text').fill('नमस्ते');
  await phoneOled.getByRole('button', { name: 'Send to OLED' }).tap();
  check(`${label}: mobile OLED image pages`, await shown(phoneOled.getByText(/accepted 1 image page/), 5000));
  await mobile.getByRole('tab', { name: 'Overview' }).tap();
  await mobile.getByRole('button', { name: 'Capture photo' }).tap();
  check(`${label}: mobile capture`, await shown(mobile.getByText(/Saved IMG_\d+\.jpg/), 8000));
  await mobile.getByRole('tab', { name: 'Media Library' }).tap();
  await mobile.locator('.library-grid').scrollIntoViewIfNeeded(); // tiles load when they scroll into view
  await mobile.locator('.library-grid .thumb img').first().waitFor({ timeout: 8000 });
  const phoneThumb = await mobile.locator('.library-grid .thumb img').first().evaluate((i) => ({ w: i.naturalWidth, blob: i.src.startsWith('blob:') }));
  check(`${label}: mobile thumbnails fetched with the pairing code`, phoneThumb.w > 0 && phoneThumb.w <= 256 && phoneThumb.blob, JSON.stringify(phoneThumb));
  await mobile.getByRole('button', { name: /^Open IMG_/ }).first().tap();
  check(`${label}: mobile photo preview (pairing code over the LAN)`, await shown(mobile.locator('dialog img.viewer-image'), 5000));
  await mobile.getByRole('button', { name: 'Close' }).tap();
  await mobile.getByRole('button', { name: /^Open VID_/ }).first().tap();
  check(`${label}: mobile video frames`, await shown(mobile.locator('dialog img.viewer-image'), 8000));
  await mobile.getByRole('button', { name: 'Close' }).tap();
  await mobile.getByRole('tab', { name: 'Prompt Studio' }).tap();
  check(`${label}: mobile Run stays disabled without an AI key`, await mobile.getByRole('button', { name: 'Run with Google Gemini' }).isDisabled());
  for (const tab of SECTIONS) {
    await mobile.getByRole('tab', { name: tab }).tap();
    await mobile.waitForTimeout(300);
    const overflow = await mobile.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
    const culprits = overflow > 0 ? await mobile.evaluate(() => [...document.querySelectorAll('main *')].filter((el) => el.getBoundingClientRect().right > window.innerWidth + 0.5 && el.checkVisibility()).slice(0, 4).map((el) => `${el.tagName}.${el.className}`).join(' ')) : '';
    check(`${label}: mobile ${tab} has no horizontal scroll`, overflow <= 0, `overflow ${overflow}px ${culprits}`);
    await shot(mobile, { path: `${OUT}${label}-mobile-${tab.split(' ')[0].toLowerCase()}.png`, fullPage: true, caret: 'initial' });
  }
  // Switching apps: the page is hidden for a while, then shown again.
  await mobile.evaluate(() => {
    Object.defineProperty(document, 'visibilityState', { value: 'hidden', configurable: true });
    document.dispatchEvent(new Event('visibilitychange'));
  });
  await mobile.waitForTimeout(6000);
  await mobile.evaluate(() => {
    Object.defineProperty(document, 'visibilityState', { value: 'visible', configurable: true });
    document.dispatchEvent(new Event('visibilitychange'));
  });
  await mobile.getByRole('tab', { name: 'Overview' }).tap();
  check(`${label}: mobile recovers after switching apps`, await shown(mobile.locator('.field', { hasText: 'Live events on' }), 8000));
  await mobile.close();

  // Unpair (Connection & AI Settings)
  await page.getByRole('tab', { name: 'Connection & AI Settings' }).click();
  await page.getByRole('region', { name: 'Pairing' }).getByRole('button', { name: 'Unpair' }).click();
  const off = await shown(page.locator('.pill-text', { hasText: 'Not connected' }), 5000);
  const stored = await page.evaluate(() => sessionStorage.getItem('visionx.pairing'));
  check(`${label}: unpair clears the code`, off && stored === null);

  check(`${label}: no CSP violations`, SHOTS !== null || violations.length === 0, violations.slice(0, 3).join(' | '));
  const other = problems.filter((p) => !/Content Security Policy|Refused/.test(p) && !/401|Unauthorized|429|Too Many Requests/.test(p));
  check(`${label}: no console errors`, other.length === 0, other.slice(0, 3).join(' | '));
  await browser.close();
}

/**
 * Connection & AI Settings → Google Gemini with a (fake) key and Test
 * connection; a Prompt Studio run confirmed in the dialog; a manual selection
 * in the Media Library → Analyze now; each answer on the OLED summary first;
 * "Send to glasses again" from AI History; then the key is removed again.
 * Gemini is the local fake; no real API is called.
 */
async function aiFlow(page, label) {
  const seenBefore = gemini.requests.length;
  await page.getByRole('tab', { name: 'Connection & AI Settings' }).click();
  const panel = page.getByRole('region', { name: 'AI provider' });
  check(`${label}: the provider is fixed to Google Gemini (model choice only)`, (await panel.getByLabel('Active provider').count()) === 0 && (await shown(panel.locator('#ai-model-select'), 5000)));
  await panel.getByLabel('Google Gemini API key').fill(FAKE_KEY);
  await panel.getByRole('button', { name: 'Save key' }).click();
  check(`${label}: AI key saved, shown only as configured`, await shown(panel.getByText(/Configured, stored in .*ai-credentials\.json/), 5000));
  check(`${label}: key input cleared after saving`, (await panel.getByLabel('Google Gemini API key').inputValue()) === '');
  const keyFile = path.join(STATE_DIR, 'ai-credentials.json');
  const mode = fs.existsSync(keyFile) ? (fs.statSync(keyFile).mode & 0o777).toString(8) : 'missing';
  check(`${label}: key file is 0600 in the state folder`, mode === '600', mode);
  const leaked = await page.evaluate((k) => document.documentElement.outerHTML.includes(k) || JSON.stringify({ ...localStorage, ...sessionStorage }).includes(k), FAKE_KEY);
  check(`${label}: key not in the page or browser storage`, !leaked);
  await panel.getByRole('button', { name: 'Test connection' }).click();
  check(`${label}: Test connection`, await shown(panel.getByText(/Connected: Google Gemini accepted the key/), 8000));
  const lookups = gemini.requests.slice(seenBefore).filter((r) => r.method === 'GET');
  check(`${label}: the key goes in a header, never in the URL`, lookups.length > 0 && lookups.every((r) => r.key === FAKE_KEY && !r.path.includes(FAKE_KEY)));
  await shot(page, { path: `${OUT}${label}-ai-settings.png`, fullPage: true, caret: 'initial' });

  await page.getByRole('tab', { name: 'Prompt Studio' }).click();
  check(`${label}: provider and model shown in Prompt Studio`, await shown(page.locator('.provider-line', { hasText: 'gemini-4-hydrogen' }), 5000));

  // A Prompt Studio run of the active prompt (latest 3 photos + 8 video
  // frames from the library) as a job, shown on the glasses.
  const runBefore = gemini.generations.length;
  let displays = (await mockState()).displayRequests;
  const run = page.getByRole('region', { name: /^Run “/ });
  await run.getByLabel('Show the answer on the glasses').check();
  await run.getByRole('button', { name: 'Run with Google Gemini' }).click();
  const confirm = page.getByRole('dialog', { name: 'Send to Google?' });
  await confirm.waitFor({ timeout: 8000 });
  check(`${label}: run confirmation with first-request warning, nothing sent yet`, (await shown(confirm.getByText(/first request to Google Gemini/), 5000)) && gemini.generations.length === runBefore);
  if (await confirm.getByLabel(/I understand/).isVisible()) await confirm.getByLabel(/I understand/).check();
  await confirm.getByRole('button', { name: 'Send to Google Gemini' }).click();
  const answer = run.getByRole('region', { name: 'Answer' });
  check(`${label}: Prompt Studio run completes, summary above the answer`, (await shown(answer.locator('.answer', { hasText: FAKE_ANSWER }), 15000)) && (await shown(answer.locator('strong', { hasText: FAKE_SUMMARY }), 5000)));
  const runReq = gemini.generations.slice(runBefore);
  const imgs = runReq[0]?.images.length ?? 0;
  const labels = runReq[0]?.texts ?? [];
  check(`${label}: run sends 3 photos + 8 labelled video frames`, runReq.length === 1 && imgs === 11 && labels.some((t) => /^Video VID_\d+\.avi \(.*no audio\): 8 still frames sampled in time order\. Frame 1 of 8/.test(t)), `${imgs} images`);
  let last = await nextAnswer(displays);
  check(`${label}: run answer paged onto the OLED, summary first (answer window)`, summaryFirst(last) && last.manual === true, JSON.stringify(last));

  // Manual selection → Analyze now: exactly the two chosen photos, once.
  await page.getByRole('tab', { name: 'Media Library' }).click();
  const picks = page.getByRole('checkbox', { name: /^Select IMG_/ });
  await picks.nth(1).waitFor({ timeout: 8000 });
  const chosen = [(await picks.nth(0).getAttribute('aria-label')).slice(7), (await picks.nth(1).getAttribute('aria-label')).slice(7)];
  await picks.nth(0).check();
  await picks.nth(1).check();
  const bar = page.getByRole('region', { name: 'Selection' });
  check(`${label}: two items selected`, await shown(bar.getByText('2 selected'), 3000));
  check(`${label}: Analyze now shows the answer on the glasses by default`, await bar.getByLabel('Show the answer on the glasses').isChecked());
  const manualBefore = gemini.generations.length;
  displays = (await mockState()).displayRequests;
  await bar.getByRole('button', { name: 'Analyze now' }).click();
  const detail = page.getByRole('region', { name: 'Job details' });
  const manualDone = await shown(detail.getByRole('region', { name: 'Answer' }).locator('strong', { hasText: FAKE_SUMMARY }), 15000);
  check(`${label}: Analyze now opens the job in AI History, summary first`, manualDone && (await selectedTab(page)) === 'AI History');
  const manualReq = gemini.generations.slice(manualBefore);
  check(`${label}: Analyze now sends exactly the selected photos`, manualReq.length === 1 && manualReq[0].images.length === 2 && chosen.every((n) => manualReq[0].texts.some((t) => t.includes(n))), `${manualReq[0]?.images.length} images`);
  check(`${label}: the job lists the selected media`, (await shown(detail.getByRole('button', { name: chosen[0] }), 3000)) && (await shown(detail.getByRole('button', { name: chosen[1] }), 1000)));
  last = await nextAnswer(displays);
  check(`${label}: Analyze now answer on the OLED, summary first`, summaryFirst(last), JSON.stringify(last));
  const selection = await (await fetch(`${BASE}/ai/selection`)).json();
  check(`${label}: the manual selection was used once`, Array.isArray(selection.keys) && selection.keys.length === 0, JSON.stringify(selection));

  // AI History: send the answer to the glasses again.
  displays = (await mockState()).displayRequests;
  const firstId = last?.answerId;
  await detail.getByRole('button', { name: 'Send to glasses again' }).click();
  last = await nextAnswer(displays);
  check(`${label}: "Send to glasses again" shows the answer again, summary first`, summaryFirst(last) && last.answerId !== firstId, JSON.stringify(last));
  check(`${label}: AI history lists both runs`, (await page.locator('.job-list li', { hasText: 'General Scene Description' }).count()) >= 2);
  await shot(page, { path: `${OUT}${label}-ai-history.png`, fullPage: true, caret: 'initial' });

  // Back to "no key" for the checks that follow.
  await page.getByRole('tab', { name: 'Connection & AI Settings' }).click();
  await panel.getByRole('button', { name: 'Remove key' }).click();
  await panel.getByRole('button', { name: 'Remove', exact: true }).click();
  check(`${label}: key removed`, (await shown(panel.getByText('Not configured'), 5000)) && !fs.existsSync(keyFile));
  await page.getByRole('tab', { name: 'Prompt Studio' }).click();
}

await run(chromium, 'chromium');
await run(webkit, 'webkit');
await backgroundWithBrowserClosed();
await failureStates();

/**
 * Background operation: pair with "Remember on this computer" (the default),
 * close the browser completely, then let the (mock) glasses ask for an
 * analysis. The gateway must handle it alone. Without an AI key the expected
 * outcome is the gateway's "AI error: no API key on the computer" note on the
 * OLED: that proves the browser-independent pipeline up to the AI call (the
 * AI call itself is covered by aiFlow above and test/jobs.test.js, against
 * the fake Gemini API).
 */
async function backgroundWithBrowserClosed() {
  console.log('\n=== background (browser closed) ===');
  const browser = await chromium.launch();
  const page = await browser.newPage();
  await page.goto(`${BASE}/#settings`);
  const pairing = page.getByRole('region', { name: 'Pairing' });
  await pairing.getByLabel('Glasses address').fill(`127.0.0.1:${MOCK_PORT}`);
  await pairing.getByRole('button', { name: 'Connect', exact: true }).click();
  await pairing.getByLabel('Pairing code').fill(CODE);
  check('background: "Remember on this computer" is on by default', await pairing.getByLabel('Remember on this computer').isChecked());
  await pairing.getByRole('button', { name: 'Pair', exact: true }).click();
  const answers = page.getByRole('region', { name: 'Answers on the glasses' });
  await answers.getByText('Connected, receiving events').waitFor({ timeout: 10000 });
  check('background: on, works with the website closed', await shown(answers.getByText(/On for 127\.0\.0\.1.*\(works with this website closed\)/), 8000));
  check('background: automatic answers on', await answers.getByLabel('Answer the glasses’ AI requests automatically').isChecked());
  await browser.close();

  const before = (await mockState()).displayTexts.length;
  await new Promise((r) => setTimeout(r, 1500));
  const sockets = (await mockState()).webSockets;
  check('background: the gateway keeps one device connection with no browser', sockets === 1, `${sockets} socket(s)`);
  await fetch(`${MOCK}/__mock/emit`, { method: 'POST', body: JSON.stringify({ event: 'ANALYZE_MEDIA', source: 'encoder', photoId: 1, requestId: 1, timeMs: 1 }) });
  let texts = [];
  for (let i = 0; i < 40; i++) {
    texts = (await mockState()).displayTexts.slice(before);
    if (texts.length) break;
    await new Promise((r) => setTimeout(r, 250));
  }
  check('background: ANALYZE_MEDIA handled with the browser closed', texts.includes('AI error: no API key on the computer'), JSON.stringify(texts));

  const again = await chromium.launch();
  const page2 = await again.newPage();
  await page2.goto(BASE);
  // The gateway remembers the pairing: the reopened page is paired without the code.
  const restored = await shown(page2.locator('.pill-text', { hasText: 'Connected' }), 10000);
  check('background: the reopened website is paired without asking for the code', restored && !(await page2.getByLabel('Pairing code').first().isVisible().catch(() => false)));
  await page2.getByRole('tab', { name: 'AI History' }).click();
  await page2.getByLabel('Source').selectOption('glasses');
  const row = page2.locator('.job-list li', { hasText: 'glasses' }).first();
  const result = await shown(row, 10000);
  const why = result ? await row.innerText() : '';
  check('background: the reopened website shows the glasses request (Source filter)', result && /No API key is saved for Google Gemini/.test(why), why);
  await page2.getByRole('tab', { name: 'Connection & AI Settings' }).click();
  await page2.getByRole('region', { name: 'Pairing' }).getByRole('button', { name: 'Unpair' }).click();
  await shown(page2.locator('.pill-text', { hasText: 'Not connected' }), 5000);
  check('background: Unpair removes the stored credential', !fs.existsSync(path.join(STATE_DIR, 'credential.json')));
  await again.close();
}
/**
 * What the wearer and the website show when something goes wrong (once, in
 * Chromium): a photo the card holds damaged, an OLED that refuses the answer
 * and "Send to glasses again", a rejected Gemini key, and other glasses at the
 * remembered address. The mock device and the fake Gemini API are told to
 * fail through their test-only controls; nothing real is involved.
 */
async function failureStates() {
  console.log('\n=== failure states (chromium) ===');
  const ctl = async (body) => (await fetch(`${MOCK}/__mock/control`, { method: 'POST', body: JSON.stringify(body) })).json();
  const emitAnalyze = (requestId) => fetch(`${MOCK}/__mock/emit`, { method: 'POST', body: JSON.stringify({ event: 'ANALYZE_MEDIA', source: 'encoder', photoId: 1, requestId, timeMs: Date.now() }) });
  const glassesId = (await ctl({})).deviceId;
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 1280, height: 860 } });
  await page.goto(`${BASE}/#settings`);
  const pairing = page.getByRole('region', { name: 'Pairing' });
  await pairing.getByLabel('Glasses address').fill(`127.0.0.1:${MOCK_PORT}`);
  await pairing.getByRole('button', { name: 'Connect', exact: true }).click();
  await pairing.getByLabel('Pairing code').fill(CODE);
  await pairing.getByRole('button', { name: 'Pair', exact: true }).click();
  await page.locator('.pill-text', { hasText: 'Connected' }).waitFor({ timeout: 10000 });
  const panel = page.getByRole('region', { name: 'AI provider' });
  await panel.getByLabel('Google Gemini API key').fill(FAKE_KEY);
  await panel.getByRole('button', { name: 'Save key' }).click();
  await shown(panel.getByText(/Configured, stored in/), 5000);

  // 1. A photo the card itself holds damaged: kept, marked in the Media Library.
  const { damagedPhoto } = await ctl({ damagedPhoto: true });
  await page.getByRole('tab', { name: 'Media Library' }).click();
  await page.getByLabel('Damaged only').check();
  const badge = page.locator('.library-grid .badge-warn', { hasText: 'Damaged: JPEG cut short' });
  const badged = await shown(badge, 15000);
  const tiles = await page.getByRole('button', { name: /^Open IMG_/ }).allTextContents().catch(() => []);
  check('failures: a photo damaged on the card shows the "Damaged: JPEG cut short" badge', badged && (await page.getByRole('button', { name: `Open ${damagedPhoto}` }).count()) === 1, `${damagedPhoto}; ${tiles.length} tile(s)`);
  await page.getByRole('button', { name: `Open ${damagedPhoto}` }).click();
  check('failures: the viewer explains the card’s own file is damaged', await shown(page.locator('dialog').getByText(/The file on the microSD card is itself damaged \(JPEG cut short\)/), 5000));
  await shot(page, { path: `${OUT}failures-damaged.png` });
  await page.keyboard.press('Escape');
  await page.getByLabel('Damaged only').uncheck();

  // 2. The OLED refuses the answer: deliveryFailed, then "Send to glasses again".
  await ctl({ failDisplay: true });
  await emitAnalyze(9001);
  await page.getByRole('tab', { name: 'AI History' }).click();
  await page.getByLabel('Source').selectOption('glasses');
  const notShown = page.locator('.job-list li', { hasText: /could not be shown on the glasses/ }).first();
  const failedRow = await shown(notShown, 15000);
  check('failures: an answer the OLED refused is listed as not shown, answer kept', failedRow && /not shown on the glasses/i.test(await notShown.innerText()), failedRow ? (await notShown.innerText()).replace(/\s+/g, ' ') : 'no row');
  await notShown.getByRole('button').click();
  const detail = page.getByRole('region', { name: 'Job details' });
  const resendButton = detail.getByRole('button', { name: 'Send to glasses again' });
  check('failures: the job offers "Send to glasses again" with the answer kept', (await shown(resendButton, 5000)) && (await shown(detail.getByRole('region', { name: 'Answer' }).locator('strong', { hasText: FAKE_SUMMARY }), 3000)));
  await ctl({ failDisplay: false });
  const displays = (await mockState()).displayRequests;
  await resendButton.click();
  const resent = await nextAnswer(displays);
  check('failures: "Send to glasses again" shows it once the OLED works again, summary first', summaryFirst(resent), JSON.stringify(resent));
  check('failures: the job is then marked shown on the glasses', await shown(page.locator('.job-list li', { hasText: 'shown on the glasses' }).first(), 8000));
  await shot(page, { path: `${OUT}failures-resend.png`, fullPage: true, caret: 'initial' });

  // 3. Google rejects the key: the API key row, the glasses job and the OLED say so.
  gemini.validKeys.clear();
  await page.getByRole('tab', { name: 'Overview' }).click();
  await page.getByRole('button', { name: 'Check now' }).click();
  const authRow = page.getByRole('list', { name: 'Status of each part' }).locator('[data-row="auth"]');
  check('failures: a rejected key shows "Rejected" in the API key status row', await shown(authRow.getByText(/^Rejected/), 10000), (await authRow.innerText().catch(() => '')).replace(/\s+/g, ' '));
  check('failures: the API key row links to the AI settings', await shown(authRow.getByRole('button', { name: 'Open AI settings' }), 2000));
  const before = (await mockState()).displayTexts.length;
  await emitAnalyze(9002);
  let texts = [];
  for (let i = 0; i < 40 && !texts.includes('AI error: key rejected'); i++) {
    await new Promise((r) => setTimeout(r, 250));
    texts = (await mockState()).displayTexts.slice(before);
  }
  check('failures: the wearer sees "AI error: key rejected" on the OLED', texts.includes('AI error: key rejected'), JSON.stringify(texts));
  await page.getByRole('tab', { name: 'AI History' }).click();
  await page.getByLabel('Source').selectOption('glasses');
  check('failures: AI History shows why the glasses request failed', await shown(page.locator('.job-list li', { hasText: /rejected the API key/ }).first(), 8000));
  await shot(page, { path: `${OUT}failures-auth.png`, fullPage: true, caret: 'initial' });
  gemini.validKeys.add(FAKE_KEY);

  // 4. Other glasses answer at the remembered address: no code is sent to them.
  await ctl({ deviceId: 'vx-ffffffffffff', dropClients: true });
  await page.getByRole('tab', { name: 'Overview' }).click();
  const deviceRow = page.getByRole('list', { name: 'Status of each part' }).locator('[data-row="device"]');
  check('failures: other glasses at the address show "Wrong glasses" in the status rows', await shown(deviceRow.getByText(/Wrong glasses: .* answers as vx-ffffffffffff, but .* is paired\. The pairing code is not sent to them\./), 10000), (await deviceRow.innerText().catch(() => '')).replace(/\s+/g, ' '));
  await page.getByRole('tab', { name: 'Connection & AI Settings' }).click();
  check('failures: the Pairing panel explains the wrong glasses', await shown(pairing.getByText(/Wrong glasses: .* now answers as vx-ffffffffffff/), 5000));
  await shot(page, { path: `${OUT}failures-wrong-glasses.png`, fullPage: true, caret: 'initial' });
  await ctl({ deviceId: glassesId, dropClients: true });
  await page.getByRole('tab', { name: 'Overview' }).click();
  check('failures: the paired glasses back at the address reconnect by themselves', await shown(page.locator('.field', { hasText: 'Live events on' }), 15000));

  // Leave nothing behind for later runs.
  await page.getByRole('tab', { name: 'Connection & AI Settings' }).click();
  await panel.getByRole('button', { name: 'Remove key' }).click();
  await panel.getByRole('button', { name: 'Remove', exact: true }).click();
  await pairing.getByRole('button', { name: 'Unpair' }).click();
  await shown(page.locator('.pill-text', { hasText: 'Not connected' }), 5000);
  await browser.close();
}
const failed = results.filter((r) => !r.ok);
console.log(`\n${results.length - failed.length}/${results.length} checks passed`);
children.forEach((c) => c.kill());
await gemini.close();
await new Promise((r) => setTimeout(r, 500)); // let the gateway exit before its state folder is removed
process.exit(failed.length ? 1 : 0);
