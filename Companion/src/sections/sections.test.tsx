import { act, cleanup, fireEvent, render, screen, within } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { App } from '../App';
import { AnalysisProvider } from '../state/analysis';
import { ConnectionProvider } from '../state/connection';
import { ApiError } from '../api/errors';
import { textScreens } from '../api/types';
import type { JobSummary } from '../api/companion';
import { FakeAiGateway } from '../test/fakeAi';
import { FakeCompanion, makeItem, NOW } from '../test/fakeCompanion';
import { fakeNavigator, SimulatedVisionX } from '../test/fakeBluetooth';
import { CODE, FakeTransport, makeStatus, makeV2Status, memoryStorage } from '../test/fakeTransport';
import { BLETransport } from '../transport/BLETransport';
import { ConnectionManager } from '../transport/ConnectionManager';

/**
 * MOCKED gateway: the AI endpoints (`true` = a Gemini key is saved) and the
 * V1 release endpoints (overview, pairing request, library, prompts,
 * selection, jobs). No real gateway, glasses or AI provider is used here.
 */
function mockAi(ai: boolean | FakeAiGateway, companion?: FakeCompanion) {
  const gateway = ai instanceof FakeAiGateway ? ai : new FakeAiGateway(ai ? ['gemini'] : []);
  gateway.companion = companion ?? gateway.companion ?? new FakeCompanion();
  gateway.install();
  return gateway;
}

type Status = ReturnType<typeof makeStatus>;

async function renderApp(opts: { connected?: boolean; status?: Status; ai?: boolean | FakeAiGateway; tab?: string; companion?: FakeCompanion } = {}) {
  const ai = mockAi(opts.ai ?? false, opts.companion);
  history.replaceState(null, '', `#${opts.tab ?? 'overview'}`);
  const wifi = new FakeTransport();
  if (opts.status) wifi.status = opts.status;
  const storage = memoryStorage();
  if (opts.connected) {
    wifi.attached = { address: '192.168.1.23', info: { name: 'VisionX V1', apiVersion: 1, firmware: '1.2.0-dev', authRequired: true, pairingCodeExists: true } };
    storage.setItem('visionx.pairing', JSON.stringify({ address: '192.168.1.23', code: CODE }));
  }
  const manager = new ConnectionManager({ transports: { wifi, ble: new BLETransport() }, storage, preferences: memoryStorage(), visible: () => true });
  await act(async () => {
    render(
      <ConnectionProvider manager={manager}>
        <AnalysisProvider>
          <App />
        </AnalysisProvider>
      </ConnectionProvider>,
    );
  });
  await settle();
  await settle();
  return { manager, wifi, ai, companion: ai.companion as FakeCompanion };
}

/** Lets pending fetches (all mocked) and the resulting renders settle. */
async function settle(ms = 0) {
  await act(async () => {
    await new Promise((r) => setTimeout(r, ms));
  });
}

const tab = (name: string) => screen.getByRole('tab', { name });
const selectedTab = () => screen.getAllByRole('tab').find((t) => t.getAttribute('aria-selected') === 'true')?.textContent;
const region = (name: string) => screen.getByRole('region', { name });
const row = (id: string) => document.querySelector(`[data-row="${id}"]`) as HTMLElement;

beforeEach(() => {
  vi.stubGlobal('IntersectionObserver', undefined);
  URL.createObjectURL = vi.fn(() => 'blob:test');
  URL.revokeObjectURL = vi.fn();
});
afterEach(() => vi.unstubAllGlobals());

// ---------------------------------------------------------------------------------------------

describe('App shell', () => {
  it('has exactly the five sections and an honest connection indicator', async () => {
    await renderApp();
    expect(screen.getAllByRole('tab').map((t) => t.textContent)).toEqual(['Overview', 'Media Library', 'Prompt Studio', 'Connection & AI Settings', 'AI History']);
    expect(screen.getAllByText('Not connected').length).toBeGreaterThan(0);
  });

  it('switches sections with the arrow keys, Home and End', async () => {
    await renderApp();
    fireEvent.keyDown(tab('Overview'), { key: 'ArrowRight' });
    expect(selectedTab()).toBe('Media Library');
    fireEvent.keyDown(tab('Media Library'), { key: 'ArrowDown' });
    expect(selectedTab()).toBe('Prompt Studio');
    fireEvent.keyDown(tab('Prompt Studio'), { key: 'End' });
    expect(selectedTab()).toBe('AI History');
    expect(document.activeElement).toBe(tab('AI History'));
    fireEvent.keyDown(tab('AI History'), { key: 'Home' });
    expect(selectedTab()).toBe('Overview');
  });

  it.each([
    ['device', 'Overview', 'overview', 'Glasses'],
    ['camera', 'Overview', 'overview', 'Quick capture'],
    ['library', 'Media Library', 'media', 'Media Library'],
    ['studio', 'Prompt Studio', 'prompt', 'Prompts'],
    ['jobs', 'AI History', 'history', 'AI History'],
    ['display', 'Connection & AI Settings', 'settings', 'OLED test'],
    ['diagnostics', 'Connection & AI Settings', 'settings', 'Diagnostics'],
    ['settings', 'Connection & AI Settings', 'settings', 'Pairing'],
  ])('opens the matching section for the old link #%s', async (hash, label, canonical, panel) => {
    await renderApp({ tab: hash, ai: true });
    expect(selectedTab()).toBe(label);
    expect(location.hash).toBe(`#${canonical}`);
    expect(region(panel)).toBeTruthy();
  });

  it('follows a hash change to an old link', async () => {
    await renderApp();
    await act(async () => {
      history.replaceState(null, '', '#display');
      window.dispatchEvent(new HashChangeEvent('hashchange'));
    });
    expect(selectedTab()).toBe('Connection & AI Settings');
    expect(location.hash).toBe('#settings');
  });

  it('lays the sections out as a sidebar on wide screens and a tab strip on phones', async () => {
    const wide = (matches: boolean) =>
      vi.stubGlobal('matchMedia', (query: string) => ({ matches, media: query, addEventListener: () => {}, removeEventListener: () => {} }));
    wide(true);
    await renderApp();
    expect(screen.getByRole('tablist').getAttribute('aria-orientation')).toBe('vertical');
    cleanup();
    wide(false);
    await renderApp();
    expect(screen.getByRole('tablist').getAttribute('aria-orientation')).toBe('horizontal');
  });

  it('reads a section’s data only once it is opened', async () => {
    const companion = new FakeCompanion();
    companion.items = [makeItem({ name: 'IMG_000001.jpg' })];
    await renderApp({ companion, ai: true });
    const reads = (prefix: string) => companion.requests.filter((r) => r.url.startsWith(prefix)).length;
    expect(reads('/library/items?')).toBe(0);
    expect(reads('/ai/jobs?')).toBe(0);
    expect(reads('/gateway/overview')).toBeGreaterThan(0); // the light global status
    fireEvent.click(tab('Media Library'));
    await settle();
    expect(reads('/library/items?')).toBe(1);
    expect(reads('/ai/jobs?')).toBe(0);
  });
});

// ---------------------------------------------------------------------------------------------

describe('Overview', () => {
  it('shows each part in its own row with its own state and age, never one merged “OK”', async () => {
    await renderApp({ ai: true });
    const rows = screen.getByRole('list', { name: 'Status of each part' });
    expect(within(rows).getAllByRole('listitem').map((li) => li.getAttribute('data-row'))).toEqual(['device', 'sync', 'internet', 'provider', 'auth', 'job']);
    expect(within(row('device')).getByText(/visionx\.local: connected, live events, pairing remembered/)).toBeTruthy();
    expect(within(row('device')).getByText('live since just now')).toBeTruthy();
    expect(within(row('sync')).getByText('Up to date.')).toBeTruthy();
    expect(within(row('internet')).getByText('Reachable from this computer.')).toBeTruthy();
    expect(within(row('internet')).getByText('checked 5 s ago')).toBeTruthy();
    expect(within(row('provider')).getByText('Answering.')).toBeTruthy();
    expect(within(row('auth')).getByText('Accepted for gemini-3.8-flash.')).toBeTruthy();
    expect(within(row('auth')).getByText('checked 1 min 0 s ago')).toBeTruthy();
    expect(within(row('job')).getByText('None running.')).toBeTruthy();
  });

  it('“Check now” asks the gateway to check the internet and the key again', async () => {
    const { companion } = await renderApp({ ai: true });
    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Check now' }));
    });
    await settle();
    expect(companion.requests.some((r) => r.method === 'POST' && r.url === '/ai/statuses/refresh')).toBe(true);
    expect(within(row('internet')).getByText('checked just now')).toBeTruthy();
  });

  it('says the local server is not running only when /gateway/health fails, and leaves the rows below unknown', async () => {
    const companion = new FakeCompanion();
    companion.health = null;
    await renderApp({ companion });
    const rows = screen.getByRole('list', { name: 'Status of each part' });
    expect(within(row('gateway')).getByText(/Not answering\./)).toBeTruthy();
    expect(within(rows).getAllByText('Unknown while the local server is not running.')).toHaveLength(6);
  });

  it('shows the wrong-glasses state and leads to pairing', async () => {
    const companion = new FakeCompanion();
    companion.overviewPatch = (o) => ({ ...o, device: { ...o.device, wrongDevice: { expected: 'vx-0a1b2c3d', found: 'vx-99ffee00', at: NOW - 3_000 } } });
    await renderApp({ companion });
    expect(within(row('device')).getByText(/Wrong glasses: visionx\.local answers as vx-99ffee00, but vx-0a1b2c3d is paired\. The pairing code is not sent/)).toBeTruthy();
    expect(within(row('device')).getByText('seen 3 s ago')).toBeTruthy();
    fireEvent.click(within(row('device')).getByRole('button', { name: 'Pair these glasses' }));
    expect(selectedTab()).toBe('Connection & AI Settings');
    expect(within(region('Pairing')).getByText(/Wrong glasses: visionx\.local now answers as vx-99ffee00/)).toBeTruthy();
  });

  it('shows a refused code, a missing key and a full disk with the step that fixes each', async () => {
    const companion = new FakeCompanion();
    companion.overviewPatch = (o) => ({ ...o, deviceAuth: { ...o.deviceAuth, state: 'authFailed' }, library: { ...o.library, lowSpace: true } });
    companion.statuses = { ...companion.statuses, auth: { state: 'noKey', at: NOW, model: null, code: null, message: null } };
    await renderApp({ companion });
    expect(within(row('device')).getByText(/refused the pairing code/)).toBeTruthy();
    expect(within(row('sync')).getByText('Stopped: this Mac is low on space.')).toBeTruthy();
    expect(within(row('auth')).getByText('No Gemini API key saved.')).toBeTruthy();
    fireEvent.click(within(row('auth')).getByRole('button', { name: 'Open AI settings' }));
    expect(selectedTab()).toBe('Connection & AI Settings');
  });

  it('shows Gemini down and a rejected key as problems, each with one full stop', async () => {
    const companion = new FakeCompanion();
    companion.statuses = {
      ...companion.statuses,
      provider: { state: 'unavailable', at: NOW - 2_000, httpStatus: 503, error: 'Google Gemini is overloaded. Try again later.' },
      auth: { state: 'failed', at: NOW - 2_000, model: null, code: 'AiAuthFailed', message: 'Google Gemini rejected the API key (missing, invalid or expired).' },
    };
    await renderApp({ companion });
    expect(row('provider').getAttribute('class')).toContain('layer-bad');
    expect(within(row('provider')).getByText('Unavailable (HTTP 503): Google Gemini is overloaded. Try again later.')).toBeTruthy();
    expect(row('auth').getAttribute('class')).toContain('layer-bad');
    expect(within(row('auth')).getByText('Rejected: Google Gemini rejected the API key (missing, invalid or expired).')).toBeTruthy();
    fireEvent.click(within(row('auth')).getByRole('button', { name: 'Open AI settings' }));
    expect(selectedTab()).toBe('Connection & AI Settings');
  });

  it('lists the gateway’s AI notices as alerts and dismisses them through the gateway', async () => {
    const companion = new FakeCompanion();
    companion.notices = ['The saved model gemini-3.1-flash is no longer offered; using gemini-3.8-flash.'];
    const ai = new FakeAiGateway(['gemini']);
    await renderApp({ companion, ai });
    const alerts = screen.getByLabelText('Alerts');
    expect(within(alerts).getByText(/no longer offered/)).toBeTruthy();
    await act(async () => {
      fireEvent.click(within(alerts).getByRole('button', { name: 'Dismiss' }));
    });
    await settle();
    expect(ai.requests.some((r) => r.method === 'DELETE' && r.url === '/ai/notices')).toBe(true);
    expect(screen.queryByLabelText('Alerts')).toBeNull();
  });

  it('shows the camera, card and fault problems the glasses report, and nothing when all is well', async () => {
    const { manager } = await renderApp({ connected: true });
    expect(screen.queryByLabelText('Alerts')).toBeNull();
    const status = makeStatus({ storageReady: false });
    status.camera.state = 'ModeError';
    status.errors.criticals = 1;
    cleanup();
    manager.dispose();
    await renderApp({ connected: true, status });
    const alerts = screen.getByLabelText('Alerts');
    expect(within(alerts).getByText(/could not return to photo size after a recording\. Photos are refused until it does/)).toBeTruthy();
    expect(within(alerts).getByText(/microSD card: NotMounted/)).toBeTruthy();
    expect(within(alerts).getByText(/1 critical error/)).toBeTruthy();
  });

  it('shows the glasses’ identity, versions and storage, and no invented battery level', async () => {
    await renderApp({ connected: true });
    const card = region('Glasses');
    expect(within(card).getByText('vx-0a1b2c3d')).toBeTruthy(); // device ID from the gateway
    expect(within(card).getByText('1.2.0-dev')).toBeTruthy();
    expect(within(card).getByText(/30 GB free of 32 GB \(6% used\)/)).toBeTruthy();
    expect(within(card).getByText('192.168.1.23')).toBeTruthy();
    expect(within(card).queryByText('Battery')).toBeNull();
    fireEvent.click(within(card).getByRole('button', { name: 'Connection settings' }));
    expect(selectedTab()).toBe('Connection & AI Settings');
  });

  it('asks to connect when not paired, and leads to the pairing panel', async () => {
    await renderApp();
    const card = region('Glasses');
    expect(within(card).getByText(/not connected to the glasses/)).toBeTruthy();
    expect(within(region('Quick capture')).getByText(/appear once this page is paired/)).toBeTruthy();
    fireEvent.click(within(card).getByRole('button', { name: 'Connect the glasses' }));
    expect(selectedTab()).toBe('Connection & AI Settings');
  });

  it('shows the glasses as the local server last read them while this page is not paired', async () => {
    const companion = new FakeCompanion();
    const summary = { at: NOW - 4_000, ageMs: 4_000, live: true, apiVersion: 2, state: 'Idle', firmware: '1.5.0', fault: null, uptimeMs: 90_000, recording: { active: false }, storage: { state: 'Ready', freeBytes: 30 * 1024 ** 3, totalBytes: 32 * 1024 ** 3 } };
    companion.overviewPatch = (o) => ({ ...o, device: { ...o.device, status: summary } });
    await renderApp({ companion });
    const card = region('Glasses');
    expect(within(card).getByText('1.5.0')).toBeTruthy();
    expect(within(card).getByText('30 GB free of 32 GB')).toBeTruthy();
    expect(within(card).getByText('As the local server last read them, 4 s ago.')).toBeTruthy();
  });

  it('shows the sync queue counts and the file being copied', async () => {
    const companion = new FakeCompanion();
    companion.items = [
      makeItem({ name: 'IMG_000001.jpg', status: 'pending', syncedAt: null }),
      makeItem({ name: 'IMG_000002.jpg', status: 'pending', syncedAt: null }),
      makeItem({ name: 'IMG_000003.jpg', status: 'failed', syncedAt: null, error: 'Size mismatch' }),
      makeItem({ name: 'IMG_000004.jpg', integrity: 'damaged', damagedReason: 'NoJpegEoi' }),
      makeItem({ name: 'VID_000005.avi', status: 'downloading', syncedAt: null }),
    ];
    companion.transfer = { key: companion.items[4].key, name: 'VID_000005.avi', kind: 'video', state: 'downloading', bytes: 512 * 1024, totalBytes: 1024 * 1024, resumedFrom: 0, startedAt: NOW };
    await renderApp({ companion });
    const counts = screen.getByLabelText('Sync queue');
    const value = (label: string) => within(counts).getByText(label).nextElementSibling?.textContent;
    expect([value('Waiting'), value('Downloading'), value('Verifying'), value('Failed'), value('Damaged on card')]).toEqual(['2', '1', '0', '1', '1']);
    const progress = screen.getByLabelText(/Copying VID_000005\.avi: 512 KB of 1\.0 MB/) as HTMLProgressElement;
    expect(progress.value).toBe(50);
    expect(within(row('sync')).getByText(/3 files to copy, 1 failed/)).toBeTruthy();
  });

  it('shows the running AI job with its elapsed time, and cancels it', async () => {
    const companion = new FakeCompanion();
    await companion.handle('/ai/jobs', 'POST', {}, null);
    const job = companion.jobs[0];
    companion.overviewPatch = (o) => ({ ...o, serverTime: NOW + 12_000, jobs: { running: { ...job, state: 'running' } as unknown as JobSummary, waiting: 1 } });
    await renderApp({ companion, ai: true });
    const panel = region('AI job');
    expect(within(panel).getByText(/from the website · running for 12 s · 1 waiting/)).toBeTruthy();
    expect(within(row('job')).getByText('General Scene Description: Analyzing, 1 waiting.')).toBeTruthy();
    await act(async () => {
      fireEvent.click(within(panel).getByRole('button', { name: 'Cancel job' }));
    });
    expect(companion.requests.some((r) => r.method === 'POST' && r.url === `/ai/jobs/${job.id}/cancel`)).toBe(true);
    fireEvent.click(within(panel).getByRole('button', { name: 'Open in AI History' }));
    expect(selectedTab()).toBe('AI History');
  });

  it('quick capture: enabled only while Idle, stop only while recording', async () => {
    await renderApp({ connected: true, status: makeStatus({ state: 'Recording', recording: true }) });
    const quick = region('Quick capture');
    expect((within(quick).getByRole('button', { name: 'Capture photo' }) as HTMLButtonElement).disabled).toBe(true);
    expect((within(quick).getByRole('button', { name: 'Stop video' }) as HTMLButtonElement).disabled).toBe(false);
  });

  it('quick capture shows success only after the glasses confirm it, and a failure as an error', async () => {
    const { wifi } = await renderApp({ connected: true });
    let resolve: (v: unknown) => void = () => {};
    wifi.handler = (_m, path) => (path === '/api/capture' ? new Promise((r) => (resolve = r)) : undefined);
    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Capture photo' }));
    });
    expect(screen.getByRole('button', { name: 'Taking photo…' })).toBeTruthy();
    expect(screen.queryByText(/Saved IMG_/)).toBeNull();
    await act(async () => {
      resolve({ photo: { id: 4, name: 'IMG_000004.jpg', sizeBytes: 48211 } });
    });
    expect(screen.getByText(/Saved IMG_000004.jpg/)).toBeTruthy();
    wifi.handler = (_m, path) => (path === '/api/capture' ? Promise.reject(new ApiError('device', 'CaptureFailed', 'The camera could not take the photo.', 500)) : undefined);
    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Capture photo' }));
    });
    expect(within(region('Quick capture')).getByText(/could not take the photo/)).toBeTruthy();
  });

  it('starts a video with the chosen length', async () => {
    const { wifi } = await renderApp({ connected: true });
    wifi.handler = (_m, path) => (path === '/api/video/start' ? { ok: true, durationMs: 20_000 } : undefined);
    fireEvent.change(screen.getByLabelText('Video length'), { target: { value: '20000' } });
    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Start video' }));
    });
    expect(wifi.calls.find((c) => c.path === '/api/video/start')?.options?.json).toEqual({ durationMs: 20_000 });
    expect(screen.getByText(/Recording for up to 20\.0 s/)).toBeTruthy();
  });
});

// ---------------------------------------------------------------------------------------------

describe('Media Library', () => {
  function library() {
    const companion = new FakeCompanion();
    companion.items = [
      makeItem({ name: 'IMG_000012.jpg', crc32: '1a2b3c4d', capturedAt: NOW - 60_000, timeValid: true, cardId: 'card-77', glassesId: 'vx-0a1b2c3d' }),
      makeItem({ name: 'VID_000004.avi' }),
      makeItem({ name: 'IMG_000011.jpg', status: 'failed', error: 'Size mismatch', syncedAt: null }),
      makeItem({ name: 'IMG_000010.jpg', integrity: 'damaged', damagedReason: 'NoJpegEoi', damagedDetail: 'No end-of-image marker.' }),
    ];
    return companion;
  }
  const libraryCalls = (c: FakeCompanion) => c.requests.filter((r) => r.url.startsWith('/library/items?')).map((r) => r.url);
  const names = (grid: HTMLElement) => within(grid).getAllByRole('button').map((b) => b.getAttribute('aria-label'));

  it('shows small lazy thumbnails (never the full file) and a placeholder for items not on this Mac', async () => {
    await renderApp({ tab: 'media', companion: library(), ai: true });
    const grid = screen.getByRole('list', { name: 'Library items, newest first' });
    const imgs = [...grid.querySelectorAll('img')];
    expect(imgs).toHaveLength(3);
    for (const img of imgs) {
      expect(img.getAttribute('loading')).toBe('lazy');
      expect(img.getAttribute('src')).toMatch(/^\/library\/items\/[^/]+\/thumb$/);
    }
    expect(grid.innerHTML).not.toContain('/file');
    expect(within(grid).getByText('Download failed')).toBeTruthy();
  });

  it('sorts oldest first, filters by kind and shows only damaged items on request', async () => {
    const companion = library();
    await renderApp({ tab: 'media', companion, ai: true });
    fireEvent.change(screen.getByLabelText('Sort'), { target: { value: 'oldest' } });
    await settle();
    expect(libraryCalls(companion).at(-1)).toContain('order=oldest');
    const grid = screen.getByRole('list', { name: 'Library items, oldest first' });
    expect(names(grid)[0]).toBe('Open IMG_000010.jpg');

    fireEvent.change(screen.getByLabelText('Kind'), { target: { value: 'video' } });
    await settle();
    expect(libraryCalls(companion).at(-1)).toContain('kind=video');
    expect(names(grid)).toEqual(['Open VID_000004.avi']);

    fireEvent.change(screen.getByLabelText('Kind'), { target: { value: '' } });
    fireEvent.click(screen.getByLabelText('Damaged only'));
    await settle();
    expect(libraryCalls(companion).at(-1)).toContain('integrity=damaged');
    expect(names(grid)).toEqual(['Open IMG_000010.jpg']);
    expect(within(grid).getByText('Damaged: JPEG cut short')).toBeTruthy();
  });

  it('searches and loads more pages', async () => {
    const companion = library();
    companion.pageSize = 2;
    await renderApp({ tab: 'media', companion, ai: true });
    const grid = screen.getByRole('list', { name: 'Library items, newest first' });
    expect(names(grid)).toEqual(['Open IMG_000012.jpg', 'Open VID_000004.avi']);
    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Load more' })); // IntersectionObserver is absent in tests
    });
    expect(names(grid)).toHaveLength(4);
    fireEvent.change(screen.getByLabelText('Search'), { target: { value: '000011' } });
    await settle(350);
    await settle();
    expect(libraryCalls(companion).at(-1)).toContain('q=000011');
    expect(names(grid)).toEqual(['Open IMG_000011.jpg']);
  });

  it('shows the metadata the gateway keeps for an item', async () => {
    await renderApp({ tab: 'media', companion: library(), ai: true });
    fireEvent.click(screen.getByRole('button', { name: 'Open IMG_000012.jpg' }));
    await settle();
    const details = within(screen.getByRole('dialog', { name: 'IMG_000012.jpg' })).getByRole('region', { name: 'Details' });
    expect(within(details).getByText(/\(1,000 bytes\)/)).toBeTruthy();
    expect(within(details).getByText('1a2b3c4d')).toBeTruthy();
    expect(within(details).getByText(/clock set over Wi-Fi/)).toBeTruthy();
    expect(within(details).getByText('card-77')).toBeTruthy();
    expect(within(details).getByText('vx-0a1b2c3d')).toBeTruthy();
    expect(within(details).getByText(/file #12 on the card/)).toBeTruthy();
    expect(within(details).getByText('ab'.repeat(32))).toBeTruthy();
  });

  it('explains a damaged file and that AI requests skip it', async () => {
    await renderApp({ tab: 'media', companion: library(), ai: true });
    fireEvent.click(screen.getByRole('button', { name: 'Open IMG_000010.jpg' }));
    await settle();
    const dialog = screen.getByRole('dialog', { name: 'IMG_000010.jpg' });
    expect(within(dialog).getByText(/itself damaged \(JPEG cut short\): No end-of-image marker\..*AI requests skip it/)).toBeTruthy();
  });

  it('multi-select → “Analyze now” sets the one-use selection and starts a job with exactly those items', async () => {
    const companion = library();
    await renderApp({ tab: 'media', companion, ai: true });
    expect(screen.queryByLabelText('Select IMG_000011.jpg')).toBeNull(); // not on this Mac: not selectable
    fireEvent.click(screen.getByLabelText('Select IMG_000012.jpg'));
    fireEvent.click(screen.getByLabelText('Select VID_000004.avi'));
    const bar = region('Selection');
    expect(within(bar).getByText('2 selected')).toBeTruthy();
    await act(async () => {
      fireEvent.click(within(bar).getByRole('button', { name: 'Analyze now' }));
    });
    await settle();
    const keys = ['visionx~photo~IMG_000012.jpg~1000', 'visionx~video~VID_000004.avi~1000'];
    const put = companion.requests.findIndex((r) => r.method === 'PUT' && r.url === '/ai/selection');
    const post = companion.requests.findIndex((r) => r.method === 'POST' && r.url === '/ai/jobs');
    expect(companion.requests[put].body).toEqual({ keys });
    expect(post).toBeGreaterThan(put);
    expect(companion.requests[post].body).toEqual({ deliverToGlasses: false }); // not paired: not shown on the glasses
    expect(companion.jobs[0]).toMatchObject({ selectionSource: 'manual', requestedKeys: keys });
    expect(companion.selection.keys).toEqual([]); // used once
    expect(selectedTab()).toBe('AI History');
    const detail = await screen.findByRole('region', { name: 'Job details' });
    expect(within(detail).getByRole('button', { name: 'IMG_000012.jpg' })).toBeTruthy();
    expect(within(detail).getByRole('button', { name: 'VID_000004.avi' })).toBeTruthy();
  });

  it('keeps a selection for the next request, and clears it', async () => {
    const companion = library();
    await renderApp({ tab: 'media', companion, ai: true });
    fireEvent.click(screen.getByLabelText('Select IMG_000012.jpg'));
    const bar = region('Selection');
    await act(async () => {
      fireEvent.click(within(bar).getByRole('button', { name: 'Use for the next request' }));
    });
    expect(companion.selection.keys).toEqual(['visionx~photo~IMG_000012.jpg~1000']);
    expect(within(bar).getByText(/1 item set for the next AI request/)).toBeTruthy();
    expect(companion.requests.some((r) => r.method === 'POST' && r.url === '/ai/jobs')).toBe(false);
    await act(async () => {
      fireEvent.click(within(bar).getByRole('button', { name: 'Clear it' }));
    });
    expect(companion.selection.keys).toEqual([]);
    expect(within(bar).queryByText(/set for the next AI request/)).toBeNull();
  });

  it('removes only the Mac copy after a confirmation that the microSD original is kept, and downloads it again', async () => {
    const companion = library();
    await renderApp({ tab: 'media', companion, ai: true });
    fireEvent.click(screen.getByRole('button', { name: 'Open IMG_000012.jpg' }));
    await settle();
    const dialog = screen.getByRole('dialog', { name: 'IMG_000012.jpg' });
    expect(within(dialog).getByRole('img', { name: 'IMG_000012.jpg' })).toBeTruthy();
    fireEvent.click(within(dialog).getByRole('button', { name: 'Remove Mac copy…' }));
    const confirm = within(dialog).getByRole('group', { name: 'Confirm removing the Mac copy' });
    expect(within(confirm).getByText(/original stays on the glasses’ microSD card/)).toBeTruthy();
    expect(companion.requests.some((r) => r.method === 'DELETE')).toBe(false); // nothing before confirming
    await act(async () => {
      fireEvent.click(within(confirm).getByRole('button', { name: 'Remove Mac copy' }));
    });
    expect(companion.requests.filter((r) => r.method === 'DELETE').map((r) => r.url)).toEqual(['/library/items/' + encodeURIComponent('visionx~photo~IMG_000012.jpg~1000')]);
    await act(async () => {
      fireEvent.click(within(dialog).getByRole('button', { name: 'Download again' }));
    });
    expect(companion.requests.some((r) => r.method === 'POST' && r.url.endsWith('/retry'))).toBe(true);
    expect(within(dialog).getAllByText('Waiting to download').length).toBeGreaterThan(0);
  });

  it('retries a failed download', async () => {
    const companion = library();
    await renderApp({ tab: 'media', companion, ai: true });
    fireEvent.click(screen.getByRole('button', { name: 'Open IMG_000011.jpg' }));
    const dialog = screen.getByRole('dialog', { name: 'IMG_000011.jpg' });
    expect(within(dialog).getByText(/The download failed: Size mismatch\. The original is still on the microSD card/)).toBeTruthy();
    await act(async () => {
      fireEvent.click(within(dialog).getByRole('button', { name: 'Retry download' }));
    });
    expect(companion.items.find((i) => i.name === 'IMG_000011.jpg')?.status).toBe('pending');
  });

  it('previews a video with frames from the gateway', async () => {
    const companion = library();
    await renderApp({ tab: 'media', companion, ai: true });
    fireEvent.click(screen.getByRole('button', { name: 'Open VID_000004.avi' }));
    await settle();
    const dialog = screen.getByRole('dialog', { name: 'VID_000004.avi' });
    expect(within(dialog).getByText(/Frame 1 of 12/)).toBeTruthy();
    fireEvent.change(within(dialog).getByLabelText('Frame'), { target: { value: '3' } });
    expect(within(dialog).getByText(/Frame 4 of 12 · 1\.2 s/)).toBeTruthy();
    expect(companion.requests.some((r) => r.url.includes('/frames?count=12'))).toBe(true);
  });
});

// ---------------------------------------------------------------------------------------------

describe('Prompt Studio', () => {
  async function studio(companion = new FakeCompanion(), connected = true) {
    companion.items = [makeItem({ name: 'IMG_000003.jpg' }), makeItem({ name: 'VID_000001.avi' })];
    const r = await renderApp({ tab: 'prompt', ai: true, companion, connected });
    return r;
  }
  const list = () => screen.getByRole('list', { name: 'Prompt profiles' });

  it('explains a missing API key and keeps Run disabled', async () => {
    await renderApp({ connected: true, tab: 'prompt', ai: false });
    expect(screen.getAllByText(/No API key is saved for Google Gemini/).length).toBeGreaterThan(0);
    expect(((await screen.findByRole('button', { name: 'Run with Google Gemini' })) as HTMLButtonElement).disabled).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Change in Connection & AI Settings' }));
    expect(selectedTab()).toBe('Connection & AI Settings');
  });

  it('edits and saves with “Default” overrides, sets active, duplicates and protects the default', async () => {
    const { companion } = await studio();
    const general = within(list()).getByRole('button', { name: /General Scene Description/ });
    expect(general.getAttribute('aria-pressed')).toBe('true');
    expect(within(general).getByText('Active')).toBeTruthy();
    expect(within(general).getByText('Default')).toBeTruthy();
    expect((screen.getByRole('button', { name: 'Delete' }) as HTMLButtonElement).disabled).toBe(true);

    fireEvent.click(within(list()).getByRole('button', { name: /Product Analysis/ }));
    fireEvent.change(screen.getByLabelText('Prompt text'), { target: { value: 'Name the product and its price.' } });
    fireEvent.change(screen.getByLabelText('Video frames'), { target: { value: '12' } });
    const photos = screen.getByLabelText('Latest photos') as HTMLSelectElement;
    expect(photos.options[0].textContent).toBe('Default (3)'); // the global default from /ai/status
    fireEvent.change(photos, { target: { value: '' } });
    expect(screen.getByText(/This prompt has unsaved changes/)).toBeTruthy();
    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Save changes' }));
    });
    expect(companion.requests.find((r) => r.method === 'PUT')?.body).toEqual({ name: 'Product Analysis', text: 'Name the product and its price.', photos: null, video: true, frames: 12 });

    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Set active' }));
    });
    expect(companion.activeId).toBe('product');
    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Duplicate' }));
    });
    expect(within(list()).getByRole('button', { name: /Product Analysis \(copy\)/ }).getAttribute('aria-pressed')).toBe('true');
  });

  it('creates and renames a prompt', async () => {
    const { companion } = await studio();
    fireEvent.click(screen.getByRole('button', { name: 'New prompt' }));
    expect((screen.getByRole('button', { name: 'Create prompt' }) as HTMLButtonElement).disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Name'), { target: { value: 'Read the sign' } });
    fireEvent.change(screen.getByLabelText('Prompt text'), { target: { value: 'Read any text in the photo.' } });
    fireEvent.change(screen.getByLabelText('Latest photos'), { target: { value: '1' } });
    fireEvent.change(screen.getByLabelText('Latest video'), { target: { value: 'no' } });
    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Create prompt' }));
    });
    expect(companion.requests.find((r) => r.method === 'POST' && r.url === '/ai/prompts')?.body).toEqual({ name: 'Read the sign', text: 'Read any text in the photo.', photos: 1, video: false, frames: null });
    fireEvent.change(screen.getByLabelText('Name'), { target: { value: 'Read signs' } });
    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Save changes' }));
    });
    expect(within(list()).getByRole('button', { name: /Read signs/ })).toBeTruthy();
  });

  it('deletes a built-in prompt as a tombstone and restores it', async () => {
    const { companion } = await studio();
    fireEvent.click(within(list()).getByRole('button', { name: /Product Analysis/ }));
    fireEvent.click(screen.getByRole('button', { name: 'Delete' }));
    const dialog = screen.getByRole('dialog', { name: 'Delete this prompt?' });
    expect(within(dialog).getByText(/Past runs in AI History keep their own copy/)).toBeTruthy();
    expect(within(dialog).getByText(/built-in prompt: it stays deleted until you restore it/)).toBeTruthy();
    await act(async () => {
      fireEvent.click(within(dialog).getByRole('button', { name: 'Delete prompt' }));
    });
    expect(within(list()).queryByRole('button', { name: /Product Analysis/ })).toBeNull();
    const restorable = screen.getByRole('heading', { name: 'Deleted built-in prompts' }).parentElement as HTMLElement;
    await act(async () => {
      fireEvent.click(within(restorable).getByRole('button', { name: 'Restore' }));
    });
    expect(companion.requests.some((r) => r.method === 'POST' && r.url === '/ai/prompts/product/reset')).toBe(true);
    expect(within(list()).getByRole('button', { name: /Product Analysis/ }).getAttribute('aria-pressed')).toBe('true');
    expect(screen.queryByRole('heading', { name: 'Deleted built-in prompts' })).toBeNull();
  });

  it('previews exactly what will be sent, fresh for every run, then runs after confirming', async () => {
    const { companion } = await studio();
    const previews = () => companion.requests.filter((r) => r.url.endsWith('/preview')).length;
    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Preview what will be sent' }));
    });
    const run = region('Run “General Scene Description”');
    const preview = within(run).getByRole('region', { name: 'Preview' });
    expect(within(preview).getByText('IMG_000003.jpg')).toBeTruthy();
    expect(within(preview).getByText('Describe the scene.')).toBeTruthy();
    expect(within(preview).getByText('You are VisionX.')).toBeTruthy();
    expect(within(preview).getByText(/Media chosen by this prompt’s own media settings: 3 latest photos, the latest video \(8 frames\)/)).toBeTruthy();
    expect(previews()).toBe(1);

    fireEvent.click(within(run).getByRole('button', { name: 'Run with Google Gemini' }));
    await settle();
    expect(previews()).toBe(2); // read again: the library may have changed
    const dialog = screen.getByRole('dialog', { name: 'Send to Google?' });
    expect(within(dialog).getByText(/IMG_000003\.jpg, VID_000001\.avi \(8 frames\)/)).toBeTruthy();
    expect(companion.requests.some((r) => r.method === 'POST' && r.url === '/ai/jobs')).toBe(false);
    fireEvent.click(within(dialog).getByLabelText(/I understand/));
    await act(async () => {
      fireEvent.click(within(dialog).getByRole('button', { name: 'Send to Google Gemini' }));
    });
    await settle();
    expect(companion.requests.find((r) => r.method === 'POST' && r.url === '/ai/jobs')?.body).toEqual({ promptId: 'general', model: 'gemini-3.8-flash', deliverToGlasses: true });
    const flow = within(run).getByRole('list', { name: 'Job progress' });
    expect(within(flow).getAllByRole('listitem').map((li) => li.textContent)).toEqual([
      'Queued (done)',
      'Waiting for media (done)',
      'Analyzing (done)',
      'Sending to the glasses (done)',
      'Completed (done)',
    ]);
    expect(within(run).getByText('A desk with a laptop and a mug.')).toBeTruthy();
    expect(within(run).getByText(/Shown, 3 pages/)).toBeTruthy();
  });

  it('says when a manual selection replaces the prompt’s media', async () => {
    const companion = new FakeCompanion();
    companion.selection = { keys: ['visionx~photo~IMG_000003.jpg~1000'], setAt: NOW, max: 16 };
    await studio(companion);
    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: 'Preview what will be sent' }));
    });
    expect(within(region('Preview')).getByText(/the manual selection from the Media Library \(used once, then cleared\)/)).toBeTruthy();
  });

  it('shows the stage a failed run stopped at', async () => {
    const companion = new FakeCompanion();
    companion.outcome = { state: 'failed', errorStage: 'media', errorCode: 'NotSynced', errorMessage: 'IMG_000003.jpg is not on this Mac yet.' };
    await studio(companion, false);
    const run = region('Run “General Scene Description”');
    expect((within(run).getByLabelText('Show the answer on the glasses') as HTMLInputElement).disabled).toBe(true);
    fireEvent.click(within(run).getByRole('button', { name: 'Run with Google Gemini' }));
    await settle();
    const dialog = screen.getByRole('dialog', { name: 'Send to Google?' });
    fireEvent.click(within(dialog).getByLabelText(/I understand/));
    await act(async () => {
      fireEvent.click(within(dialog).getByRole('button', { name: 'Send to Google Gemini' }));
    });
    await settle();
    expect(within(run).getByText(/Failed during getting the media: IMG_000003\.jpg is not on this Mac yet\./)).toBeTruthy();
    const steps = within(within(run).getByRole('list', { name: 'Job progress' })).getAllByRole('listitem').map((li) => li.textContent);
    expect(steps.slice(0, 3)).toEqual(['Queued (done)', 'Waiting for media (failed here)', 'Analyzing (not reached)']);
  });
});

// ---------------------------------------------------------------------------------------------

describe('Connection & AI Settings: pairing', () => {
  async function findGlasses(companion = new FakeCompanion()) {
    const r = await renderApp({ tab: 'settings', companion });
    const pairing = region('Pairing');
    expect((within(pairing).getByLabelText('Glasses address') as HTMLInputElement).placeholder).toBe('visionx.local');
    await act(async () => {
      fireEvent.click(within(pairing).getByRole('button', { name: 'Connect' }));
    });
    await settle();
    return { ...r, pairing };
  }

  it('connects to visionx.local by default, has the glasses show the code, and pairs with it', async () => {
    const { wifi, companion, manager, pairing } = await findGlasses();
    expect(wifi.attached?.address).toBe('visionx.local');
    expect(manager.getState().phase).toBe('needsPairing');
    await act(async () => {
      fireEvent.click(within(pairing).getByRole('button', { name: 'Show code on glasses' }));
    });
    expect(companion.requests.find((r) => r.url === '/gateway/pair/request')).toMatchObject({ method: 'POST', body: {} });
    expect(within(pairing).getByText(/The glasses show the pairing code on the OLED now\. Type it below\. \(60 s left\)/)).toBeTruthy();
    expect((within(pairing).getByLabelText('Remember on this computer') as HTMLInputElement).checked).toBe(true);
    fireEvent.change(within(pairing).getByLabelText('Pairing code'), { target: { value: CODE } });
    await act(async () => {
      fireEvent.click(within(pairing).getByRole('button', { name: 'Pair' }));
    });
    await settle();
    expect(manager.getState().phase).toBe('connected');
    expect(within(pairing).getByText('Paired with')).toBeTruthy();
    expect(document.body.textContent).not.toContain(CODE);
  });

  it('waits out the Retry-After of a 429 before asking again', async () => {
    const companion = new FakeCompanion();
    companion.pairReply = { status: 429, body: { error: { code: 'TooSoon', message: 'Shown moments ago.', retryAfterS: 12 } }, headers: { 'Retry-After': '12' } };
    const { pairing } = await findGlasses(companion);
    await act(async () => {
      fireEvent.click(within(pairing).getByRole('button', { name: 'Show code on glasses' }));
    });
    const again = within(pairing).getByRole('button', { name: 'Show code on glasses (in 12 s)' }) as HTMLButtonElement;
    expect(again.disabled).toBe(true);
    expect(within(pairing).getByText(/The code was shown moments ago: look at the glasses/)).toBeTruthy();
  });

  it.each([
    [409, 'DeviceBusy', /recording a video\. Stop the recording/],
    [503, 'NotPaired', /no pairing code yet\. Restart them/],
    [501, 'NotSupported', /This firmware cannot show the code on request/],
  ])('explains a %i from the glasses', async (status, code, text) => {
    const companion = new FakeCompanion();
    companion.pairReply = { status, body: { error: { code, message: 'This firmware cannot show the code on request; use auth show on the USB console.' } } };
    const { pairing } = await findGlasses(companion);
    await act(async () => {
      fireEvent.click(within(pairing).getByRole('button', { name: 'Show code on glasses' }));
    });
    expect(within(pairing).getByText(text)).toBeTruthy();
    expect((within(pairing).getByRole('button', { name: 'Show code on glasses' }) as HTMLButtonElement).disabled).toBe(false);
  });

  it('turns “Remember on this computer” on through the gateway and unpairs', async () => {
    const { wifi, manager } = await renderApp({ connected: true, tab: 'settings' });
    const pairing = region('Pairing');
    expect(await within(pairing).findByText('No')).toBeTruthy();
    await act(async () => {
      fireEvent.click(within(pairing).getByLabelText('Remember on this computer'));
    });
    expect(wifi.backgroundPosts).toEqual([{ path: '/gateway/background', json: { enabled: true } }]);
    expect(manager.rememberPairing()).toBe(true);
    expect(within(pairing).getByText('Yes, for 192.168.1.23')).toBeTruthy();
    await act(async () => {
      fireEvent.click(within(pairing).getByRole('button', { name: 'Unpair' }));
    });
    expect(wifi.disconnected).toBeGreaterThan(0);
    expect(manager.getState().phase).toBe('idle');
    expect(within(pairing).getByLabelText('Glasses address')).toBeTruthy();
    expect(document.body.textContent).not.toContain(CODE);
  });

  it('disables Bluetooth in a browser without Web Bluetooth, with the reason', async () => {
    await renderApp({ tab: 'settings' });
    expect((screen.getByLabelText('Bluetooth') as HTMLInputElement).disabled).toBe(true);
    expect(screen.getByText(/no Web Bluetooth/)).toBeTruthy();
  });

  it('shows the glasses’ Wi-Fi only when paired over Wi-Fi', async () => {
    await renderApp({ tab: 'settings' });
    expect(within(region('Glasses Wi-Fi')).getByText(/Unavailable: .*Pair over Wi-Fi first/)).toBeTruthy();
    cleanup();
    await renderApp({ connected: true, tab: 'settings' });
    expect(await within(region('Glasses Wi-Fi')).findByText('HomeNet')).toBeTruthy();
    expect(screen.getByText(/no API for camera image settings, OLED brightness/)).toBeTruthy();
  });
});

describe('Connection & AI Settings: Google Gemini and answers', () => {
  it('saves a key through the gateway only, never shows it again, tests it and removes it', async () => {
    const ai = new FakeAiGateway();
    await renderApp({ tab: 'settings', ai });
    const panel = await screen.findByRole('region', { name: 'AI provider' });
    expect(within(panel).getByText('Not configured')).toBeTruthy();
    const input = within(panel).getByLabelText('Google Gemini API key') as HTMLInputElement;
    expect(input.type).toBe('password');
    fireEvent.change(input, { target: { value: 'test-gemini-key-not-real' } });
    await act(async () => {
      fireEvent.click(within(panel).getByRole('button', { name: 'Save key' }));
    });
    expect(ai.requests.find((r) => r.url === '/ai/keys/gemini')?.body).toEqual({ apiKey: 'test-gemini-key-not-real' });
    expect(input.value).toBe('');
    expect(within(panel).getByText(/Configured, stored in macOS Keychain/)).toBeTruthy();
    expect(document.body.innerHTML).not.toContain('SECRET_KEY');
    expect(window.localStorage.length + window.sessionStorage.length).toBe(0);

    await act(async () => {
      fireEvent.click(within(panel).getByRole('button', { name: 'Test connection' }));
    });
    expect(within(panel).getByText(/Connected: Google Gemini accepted the key/)).toBeTruthy();
    expect(ai.requests.find((r) => r.url === '/ai/test')?.body).toEqual({ model: 'gemini-3.8-flash' });

    ai.test = () => ({ status: 502, body: { error: { code: 'AiAuthFailed', message: 'Google Gemini rejected the API key.' } } });
    await act(async () => {
      fireEvent.click(within(panel).getByRole('button', { name: 'Test connection' }));
    });
    expect(within(panel).getByRole('alert').textContent).toMatch(/rejected the API key/);

    fireEvent.click(within(panel).getByRole('button', { name: 'Remove key' }));
    await act(async () => {
      fireEvent.click(within(panel).getByRole('button', { name: 'Remove' }));
    });
    expect(ai.configured).toBe(false);
    expect(within(panel).getByText('Not configured')).toBeTruthy();
  });

  it('switches the model; Prompt Studio shows the one in use', async () => {
    const ai = new FakeAiGateway(['gemini']);
    await renderApp({ tab: 'settings', ai });
    const panel = await screen.findByRole('region', { name: 'AI provider' });
    expect(within(panel).queryByLabelText('Active provider')).toBeNull();
    const models = within(panel).getByLabelText('Model') as HTMLSelectElement;
    expect([...models.options].map((o) => o.value)).toEqual(['gemini-3.8-flash', 'gemini-3.5-flash-lite']);
    await act(async () => {
      fireEvent.change(models, { target: { value: 'gemini-3.5-flash-lite' } });
    });
    expect(ai.requests.filter((r) => r.url === '/ai/settings').map((r) => r.body)).toEqual([{ model: 'gemini-3.5-flash-lite' }]);
    fireEvent.click(tab('Prompt Studio'));
    await settle();
    const inUse = region('AI provider');
    expect(within(inUse).getByText('gemini-3.5-flash-lite')).toBeTruthy();
  });

  it('shows the remembered test result and the gateway’s notices', async () => {
    const ai = new FakeAiGateway(['gemini']);
    ai.lastTest = { ok: false, model: 'gemini-3.8-flash', at: 1_780_000_000_000, code: 'AiAuthFailed', message: 'Google Gemini rejected the API key.' };
    ai.notices = ['The saved model gemini-3.1-flash is no longer offered; using gemini-3.8-flash.'];
    await renderApp({ tab: 'settings', ai });
    const panel = await screen.findByRole('region', { name: 'AI provider' });
    expect(within(panel).getByText(/Failed for gemini-3\.8-flash, .*: Google Gemini rejected the API key\./)).toBeTruthy();
    expect(within(panel).getByText(/no longer offered; using gemini-3\.8-flash/)).toBeTruthy();
  });

  it('saves the global default media and the timeouts', async () => {
    const ai = new FakeAiGateway(['gemini']);
    await renderApp({ tab: 'settings', ai });
    const panel = region('AI defaults');
    const save = within(panel).getByRole('button', { name: 'Save defaults' }) as HTMLButtonElement;
    expect(save.disabled).toBe(true);
    fireEvent.change(within(panel).getByLabelText('Latest photos'), { target: { value: '2' } });
    fireEvent.change(within(panel).getByLabelText('Analysis (s)'), { target: { value: '120' } });
    await act(async () => {
      fireEvent.click(save);
    });
    expect(ai.requests.find((r) => r.url === '/ai/settings')?.body).toEqual({ media: { photos: 2, video: true, frames: 8 }, timeouts: { analysisS: 120, mediaWaitS: 60 } });
    expect(ai.media.photos).toBe(2);
    expect(ai.timeouts.analysisS).toBe(120);
  });

  it('switches automatic answers through POST /gateway/background/settings', async () => {
    const { wifi } = await renderApp({ connected: true, tab: 'settings', ai: true });
    const panel = region('Answers on the glasses');
    const auto = (await within(panel).findByLabelText('Answer the glasses’ AI requests automatically')) as HTMLInputElement;
    expect(auto.checked).toBe(true);
    await act(async () => {
      fireEvent.click(auto);
    });
    expect(wifi.backgroundPosts).toContainEqual({ path: '/gateway/background/settings', json: { autoAnswer: false } });
    expect(within(panel).getByText('Connected, receiving events')).toBeTruthy();
  });

  it('asks to pair before the answers switch', async () => {
    await renderApp({ tab: 'settings' });
    expect(within(region('Answers on the glasses')).getByText(/Unavailable: pair over Wi-Fi first/)).toBeTruthy();
  });
});

describe('Connection & AI Settings: OLED test and diagnostics', () => {
  it('counts UTF-8 bytes against the 480-byte limit, previews line breaks and sends the text', async () => {
    const { wifi } = await renderApp({ connected: true, tab: 'display' });
    const oled = region('OLED test');
    fireEvent.change(within(oled).getByLabelText('Text'), { target: { value: 'Hello there, this wraps by words' } });
    expect(within(oled).getByText(/32\/480 bytes/)).toBeTruthy();
    expect(within(oled).getByLabelText('Screen 1 of 1').textContent).toContain('Hello there, this');
    wifi.handler = (_m, path) => (path === '/api/display' ? { ok: true, cleared: false, pages: 2, truncatedOnDisplay: false } : undefined);
    await act(async () => {
      fireEvent.click(within(oled).getByRole('button', { name: 'Send to OLED' }));
    });
    expect(within(oled).getByText('The glasses accepted the text: 2 screens.')).toBeTruthy();
    wifi.handler = (_m, path) => (path === '/api/display' ? Promise.reject(new ApiError('unreachable', 'DeviceUnreachable', 'The glasses cannot be reached.')) : undefined);
    await act(async () => {
      fireEvent.click(within(oled).getByRole('button', { name: 'Send to OLED' }));
    });
    expect(within(oled).getByRole('alert').textContent).toMatch(/cannot be reached/);
  });

  it('counts a short text as one screen although the firmware reports pages 0 (PROTOCOL.md 6.6)', async () => {
    const { wifi } = await renderApp({ connected: true, tab: 'display' });
    const oled = region('OLED test');
    fireEvent.change(within(oled).getByLabelText('Text'), { target: { value: 'Hello' } });
    // test/fixtures/contract/device/http_display_short.json, as recorded by the firmware
    wifi.handler = (_m, path) => (path === '/api/display' ? { ok: true, cleared: false, pages: 0, truncatedOnDisplay: false } : undefined);
    await act(async () => {
      fireEvent.click(within(oled).getByRole('button', { name: 'Send to OLED' }));
    });
    expect(within(oled).getByText('The glasses accepted the text: 1 screen.')).toBeTruthy();
    await act(async () => {
      wifi.events.at(-1)?.emit({ event: 'DISPLAY_UPDATE', timeMs: 1, source: 'dashboard', cleared: false, text: 'Hello', pages: 0 });
    });
    expect(within(oled).getByText(/Last display change reported by the glasses \(dashboard\): “Hello”, 1 screen\./)).toBeTruthy();
    await act(async () => {
      wifi.events.at(-1)?.emit({ event: 'DISPLAY_UPDATE', timeMs: 2, source: 'dashboard', cleared: true, text: '', pages: 0 });
    });
    expect(within(oled).getByText(/Last display change reported by the glasses \(dashboard\): cleared\./)).toBeTruthy();
    expect(textScreens({ pages: 3, cleared: false })).toBe(3);
  });

  it('shows “Unavailable” (never zeros) while not connected', async () => {
    await renderApp({ tab: 'diagnostics' });
    const diag = region('Diagnostics');
    expect(within(diag).getAllByText('Unavailable')).toHaveLength(7);
    expect(diag.textContent).not.toMatch(/\b0\b/);
    expect(within(region('OLED test')).getByText(/Unavailable: connect to the glasses/)).toBeTruthy();
  });

  it('shows the v2 diagnostics the glasses report: heap, PSRAM, stacks, loop stalls, OLED and touch', async () => {
    await renderApp({ connected: true, tab: 'diagnostics', status: makeV2Status() });
    const diag = region('Diagnostics');
    expect(within(diag).getByText(/148 KB free/)).toBeTruthy();
    expect(within(diag).getByText(/lowest 96 KB · largest block 64 KB/)).toBeTruthy();
    expect(within(diag).getByText('3.0 MB free')).toBeTruthy();
    expect(within(diag).getByText(/loop 2\.0 KB · HTTP 1\.5 KB · Bluetooth not running/)).toBeTruthy();
    expect(within(diag).getByText(/2 stalls over 250 ms/)).toBeTruthy();
    expect(within(diag).getByText(/longest pass 412 ms · watchdog on/)).toBeTruthy();
    expect(within(diag).getByText(/1 init failures · 2\/2 recoveries/)).toBeTruthy();
    expect(within(diag).getByText(/3 edge overflows · 14 edges replayed/)).toBeTruthy();
  });

  it('says which numbers an older firmware does not report', async () => {
    await renderApp({ connected: true, tab: 'diagnostics' });
    expect(within(region('Diagnostics')).getAllByText(/Not reported by this firmware/)).toHaveLength(5); // heap, PSRAM, stacks, loop, AI requests
  });

  it('shows versions, recent errors and the Wi-Fi link as the glasses report them', async () => {
    const status = makeStatus();
    status.errors = { warnings: 1, errors: 1, criticals: 0, recent: [{ sequence: 7, timeMs: 61_000, source: 'Camera', severity: 'Error', event: 'InitFailed', code: 9, codeName: 'ResolutionFailed' }] };
    await renderApp({ connected: true, tab: 'diagnostics', status });
    const versions = region('Connection and versions');
    expect(within(versions).getByText('1.2.0-dev')).toBeTruthy();
    expect(within(versions).getByText(/Bluetooth only \(website: VXB2\)/)).toBeTruthy();
    expect(within(region('Recent device errors')).getByText('ResolutionFailed')).toBeTruthy();
    expect(within(region('Wi-Fi link')).getByText('-55 dBm · channel 6')).toBeTruthy();
    expect(screen.queryByRole('region', { name: 'Bluetooth link (this browser)' })).toBeNull();
    expect(document.body.textContent).not.toContain(CODE);
  });
});

// ---------------------------------------------------------------------------------------------

describe('AI History', () => {
  const KEY = 'visionx~photo~IMG_000003.jpg~1000';
  async function historyWith(outcome: FakeCompanion['outcome'] = { state: 'done', summary: 'Short summary.', answer: 'Full answer.\nSecond line of the answer.' }, deliverToGlasses = false) {
    const companion = new FakeCompanion();
    companion.items = [makeItem({ name: 'IMG_000003.jpg' })];
    companion.outcome = outcome;
    const created = await companion.handle('/ai/jobs', 'POST', { mediaKeys: [KEY], deliverToGlasses }, null);
    const id = (created!.body as { id: string }).id;
    if (outcome.state !== 'queued') await companion.handle(`/ai/jobs/${id}`, 'GET', null, null);
    const writeText = vi.fn(async () => {});
    Object.defineProperty(navigator, 'clipboard', { value: { writeText }, configurable: true });
    const r = await renderApp({ tab: 'history', ai: new FakeAiGateway(['gemini']), companion });
    return { ...r, id, writeText };
  }
  const open = async () => {
    fireEvent.click(screen.getByRole('button', { name: /General Scene Description/ }));
    await settle();
    return region('Job details');
  };
  const jobCalls = (c: FakeCompanion) => c.requests.filter((r) => r.method === 'GET' && r.url.startsWith('/ai/jobs?')).map((r) => r.url);

  it('lists jobs summary first with source and duration, then the full answer, the prompt snapshot and copy', async () => {
    const { writeText } = await historyWith();
    const list = screen.getByRole('list', { name: 'Analyses, newest first' });
    const item = within(list).getByRole('button', { name: /General Scene Description/ });
    expect(within(item).getByText('Completed')).toBeTruthy();
    expect(within(item).getByText('Short summary.')).toBeTruthy();
    expect(item.textContent).toMatch(/website · took 4 s/);
    const detail = await open();
    const answer = within(detail).getByRole('region', { name: 'Answer' });
    expect(answer.textContent?.indexOf('Short summary.')).toBeLessThan(answer.textContent?.indexOf('Full answer.') ?? 0); // summary first
    expect(answer.textContent).toContain('Full answer.\nSecond line of the answer.');
    expect(within(detail).getByText('Describe the scene.', { selector: 'pre' })).toBeTruthy();
    expect(within(detail).getByText(/took 4 s/)).toBeTruthy();
    await act(async () => {
      fireEvent.click(within(detail).getByRole('button', { name: 'Copy answer' }));
    });
    expect(writeText).toHaveBeenCalledWith('Full answer.\nSecond line of the answer.');
  });

  it('filters by state, source and date through the gateway', async () => {
    const companion = new FakeCompanion();
    companion.items = [makeItem({ name: 'IMG_000003.jpg' })];
    companion.addJob({ mediaKeys: [KEY] }, 'glasses');
    companion.outcome = { state: 'failed', errorStage: 'ai', errorCode: 'AiAuthFailed', errorMessage: 'Google Gemini rejected the API key.' };
    companion.addJob({ mediaKeys: [KEY] }, 'website');
    await renderApp({ tab: 'history', ai: true, companion });
    const list = () => screen.getByRole('list', { name: 'Analyses, newest first' });
    expect(within(list()).getAllByRole('listitem')).toHaveLength(2);

    fireEvent.change(screen.getByLabelText('State'), { target: { value: 'failed' } });
    await settle();
    expect(jobCalls(companion).at(-1)).toContain('state=failed');
    expect(within(list()).getAllByRole('listitem')).toHaveLength(1);
    expect(within(list()).getByText('Google Gemini rejected the API key.')).toBeTruthy();

    fireEvent.change(screen.getByLabelText('State'), { target: { value: '' } });
    fireEvent.change(screen.getByLabelText('Source'), { target: { value: 'glasses' } });
    await settle();
    expect(jobCalls(companion).at(-1)).toContain('trigger=glasses');
    expect(within(list()).getAllByRole('listitem')).toHaveLength(1);
    expect(within(list()).getByText(/glasses · took/)).toBeTruthy();

    fireEvent.change(screen.getByLabelText('Source'), { target: { value: 'website' } });
    await settle();
    expect(jobCalls(companion).at(-1)).toContain('trigger=website%2Crerun%2Cupload');

    fireEvent.change(screen.getByLabelText('From'), { target: { value: '2026-06-02' } });
    await settle();
    expect(jobCalls(companion).at(-1)).toMatch(/from=\d+/);
    expect(screen.getByText('No analyses match these filters.')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Show all' }));
    await settle();
    expect(within(list()).getAllByRole('listitem')).toHaveLength(2);
  });

  it('opens a job’s media in the Media Library', async () => {
    await historyWith();
    const detail = await open();
    fireEvent.click(within(detail).getByRole('button', { name: 'IMG_000003.jpg' }));
    await settle();
    expect(selectedTab()).toBe('Media Library');
    expect(screen.getByRole('dialog', { name: 'IMG_000003.jpg' })).toBeTruthy();
  });

  it('reruns only after a confirmation that Google Gemini is called again', async () => {
    const { companion } = await historyWith();
    const detail = await open();
    fireEvent.click(within(detail).getByRole('button', { name: 'Rerun…' }));
    const dialog = screen.getByRole('dialog', { name: 'Rerun this analysis' });
    expect(within(dialog).getByText(/This calls Google Gemini again: the same media and the same prompt snapshot .* billed to your API key again/)).toBeTruthy();
    expect(within(dialog).getByText(/\(same as the original job\)/)).toBeTruthy();
    await act(async () => {
      fireEvent.change(within(dialog).getByLabelText('Model'), { target: { value: 'gemini-3.5-flash-lite' } });
    });
    expect(within(dialog).getByText(/\(different from the original job\)/)).toBeTruthy();
    expect(companion.requests.some((r) => r.url.endsWith('/rerun'))).toBe(false);
    await act(async () => {
      fireEvent.click(within(dialog).getByRole('button', { name: 'Call Google Gemini again' }));
    });
    expect(companion.requests.find((r) => r.url.endsWith('/rerun'))?.body).toEqual({ model: 'gemini-3.5-flash-lite', deliverToGlasses: false });
  });

  it('sends an answer that was not shown on the glasses again', async () => {
    const { companion, id } = await historyWith(
      { state: 'deliveryFailed', answer: 'Full answer.', errorStage: 'delivery', errorCode: 'DeviceUnreachable', errorMessage: 'The glasses did not answer.' },
      true,
    );
    const detail = await open();
    expect(within(detail).getByText(/Not shown on the glasses during sending the answer to the glasses: The glasses did not answer\./)).toBeTruthy();
    await act(async () => {
      fireEvent.click(within(detail).getByRole('button', { name: 'Send to glasses again' }));
    });
    await settle();
    expect(companion.requests.some((r) => r.method === 'POST' && r.url === `/ai/jobs/${id}/resend`)).toBe(true);
    expect(within(detail).getByText(/Shown, 3 pages/)).toBeTruthy();
  });

  it('sends a completed answer to the glasses again', async () => {
    const { companion, id } = await historyWith();
    const detail = await open();
    expect(within(detail).getByText('Not sent to the glasses')).toBeTruthy();
    await act(async () => {
      fireEvent.click(within(detail).getByRole('button', { name: 'Send to glasses again' }));
    });
    await settle();
    expect(companion.requests.some((r) => r.method === 'POST' && r.url === `/ai/jobs/${id}/resend`)).toBe(true);
    expect(within(detail).getByText(/Shown, 3 pages/)).toBeTruthy();
  });

  it('cancels a running job', async () => {
    const { companion, id } = await historyWith({ state: 'running' });
    const detail = await open();
    const steps = within(within(detail).getByRole('list', { name: 'Job progress' })).getAllByRole('listitem').map((li) => li.textContent);
    expect(steps).toContain('Analyzing (in progress)');
    expect(within(detail).queryByRole('button', { name: 'Send to glasses again' })).toBeNull();
    await act(async () => {
      fireEvent.click(within(detail).getByRole('button', { name: 'Cancel job' }));
    });
    await settle();
    expect(companion.requests.some((r) => r.method === 'POST' && r.url === `/ai/jobs/${id}/cancel`)).toBe(true);
    expect(within(detail).getByText(/Cancelled\. Nothing more is sent for this job/)).toBeTruthy();
  });
});

// ---------------------------------------------------------------------------------------------

describe('Connected over Bluetooth', () => {
  async function renderBle(hash: string, companion?: FakeCompanion) {
    mockAi(true, companion);
    history.replaceState(null, '', `#${hash}`);
    const ble = new FakeTransport();
    const manager = new ConnectionManager({ transports: { wifi: new FakeTransport(), ble }, storage: memoryStorage(), preferences: memoryStorage(), visible: () => true });
    await act(async () => {
      render(
        <ConnectionProvider manager={manager}>
          <AnalysisProvider>
            <App />
          </AnalysisProvider>
        </ConnectionProvider>,
      );
    });
    await act(async () => {
      await manager.selectTransport('ble');
      await manager.connect('');
      await manager.pair(CODE);
    });
    return manager;
  }

  it('still shows the Mac’s media library (it lives on this computer, not on the Bluetooth link)', async () => {
    const companion = new FakeCompanion();
    companion.items = [makeItem({ name: 'IMG_000009.jpg' })];
    const manager = await renderBle('media', companion);
    expect(manager.getState()).toMatchObject({ phase: 'connected', transport: 'ble' });
    expect(await screen.findByRole('button', { name: 'Open IMG_000009.jpg' })).toBeTruthy();
  });

  it('allows OLED text but not image pages', async () => {
    await renderBle('display');
    const oled = region('OLED test');
    expect((within(oled).getByLabelText('Image') as HTMLInputElement).disabled).toBe(true);
    fireEvent.change(within(oled).getByLabelText('Text'), { target: { value: 'नमस्ते' } });
    expect(within(oled).getByText(/Connected over Bluetooth: text only\. Image pages .* need Wi-Fi; 4 characters of this text will show as/)).toBeTruthy();
  });

  it('cannot show answers on the glasses over Bluetooth; Wi-Fi settings and answers need Wi-Fi', async () => {
    await renderBle('prompt');
    const deliver = (await screen.findByLabelText('Show the answer on the glasses')) as HTMLInputElement;
    expect(deliver.disabled).toBe(true);
    expect(deliver.checked).toBe(false);
    fireEvent.click(tab('Connection & AI Settings'));
    expect(within(region('Glasses Wi-Fi')).getByText(/Bluetooth does not carry the network functions/)).toBeTruthy();
    expect(within(region('Answers on the glasses')).getByText(/Unavailable: pair over Wi-Fi first/)).toBeTruthy();
  });

  it('shows the link diagnostics with the simulated device: MTU, frame size and matching versions', async () => {
    mockAi(false);
    history.replaceState(null, '', '#diagnostics');
    const sim = new SimulatedVisionX();
    sim.mtu = 185;
    const ble = new BLETransport(() => fakeNavigator(sim), () => true);
    const manager = new ConnectionManager({ transports: { wifi: new FakeTransport(), ble }, storage: memoryStorage(), preferences: memoryStorage(), visible: () => true });
    await act(async () => {
      render(
        <ConnectionProvider manager={manager}>
          <AnalysisProvider>
            <App />
          </AnalysisProvider>
        </ConnectionProvider>,
      );
    });
    await act(async () => {
      await manager.selectTransport('ble');
      await manager.connect('');
      await manager.pair(CODE);
    });
    await settle(1100); // the Bluetooth readouts refresh every second while shown
    const link = region('Bluetooth link (this browser)');
    expect(within(link).getByText('185 bytes')).toBeTruthy();
    expect(within(link).getByText('182 bytes (header included)')).toBeTruthy();
    const versions = region('Connection and versions');
    expect(within(versions).getByText(/Info VXB2 · session VXB2/)).toBeTruthy();
    expect(within(versions).getByText(/Info 1 · session 1/)).toBeTruthy();
    fireEvent.click(tab('Overview'));
    expect((within(region('Quick capture')).getByRole('button', { name: 'Capture photo' }) as HTMLButtonElement).disabled).toBe(false);
    await act(async () => {
      await manager.disconnect();
    });
    expect(sim.connected).toBe(false);
    manager.dispose();
  });
});
