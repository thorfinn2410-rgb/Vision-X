// The firmware's recorded responses (test/fixtures/contract/device, copied
// from the firmware repo by scripts/contract-sync.mjs) through the website's
// real Bluetooth transport and error interpretation.

import { describe, expect, it } from 'vitest';
import { ApiError, errorFromResponse } from '../../api/errors';
import type { DeviceEvent } from '../../api/types';
import { fakeNavigator, SimulatedVisionX } from '../../test/fakeBluetooth';
import { CODE } from '../../test/fakeTransport';
import { BLETransport } from '../BLETransport';

const RAW = import.meta.glob('../../../test/fixtures/contract/device/*.json', { eager: true, query: '?raw', import: 'default' }) as Record<string, string>;
const raw = (file: string) => RAW[`../../../test/fixtures/contract/device/${file}`];
const HAVE = raw('MANIFEST.json') !== undefined;
const fixture = (file: string) => JSON.parse(raw(file)) as Record<string, unknown>;
const manifest = (): Array<{ file: string; kind: string; route?: string; notes: string }> => (HAVE ? (JSON.parse(raw('MANIFEST.json')) as never) : []);

describe.skipIf(!HAVE)('contract: recorded Bluetooth responses (firmware → website)', () => {
  it('info, auth with DEVICE_CONNECTED, status, photos, capture and display parse as the website expects', async () => {
    const sim = new SimulatedVisionX();
    sim.mtu = 185;
    for (const [op, file] of Object.entries({ info: 'ble_info.json', auth: 'ble_auth.json', status: 'ble_status.json', photos: 'ble_photos_after.json', capture: 'ble_capture.json', display: 'ble_display.json' })) {
      sim.replies[op] = fixture(file);
    }
    sim.afterAuth = fixture('ws_device_connected.json');
    const events: DeviceEvent[] = [];
    const t = new BLETransport(() => fakeNavigator(sim), () => true);
    const { info } = await t.connect();
    expect(info).toMatchObject({ name: 'VisionX V1', apiVersion: 2, firmware: '1.5.0', deviceId: 'vx-0123456789ab', displayWindowPages: 7 });
    t.setCredentials(CODE);
    t.openEvents({ onEvent: (e) => events.push(e), onState: () => undefined, onAuthFailed: () => undefined, onResync: () => undefined });
    const status = await t.call<{ apiVersion: number; device: { bootId: string }; network: { clients: { bluetooth: number } } }>('GET', '/api/status');
    expect(status).toMatchObject({ apiVersion: 2, device: { bootId: '9f8e7d6c' }, network: { clients: { bluetooth: 1 } } });
    expect(events.map((e) => e.event)).toContain('DEVICE_CONNECTED');
    const photos = await t.call<{ photos: Array<{ id: number; name: string; sizeBytes: number }>; more: boolean }>('GET', '/api/photos', { query: { limit: 2 } });
    expect(photos.photos.map((p) => [p.id, p.name, p.sizeBytes])).toEqual([[39, 'IMG_000039.jpg', 51022], [40, 'IMG_000040.jpg', 48211]]);
    const capture = await t.call<{ photo: { id: number; name: string } }>('POST', '/api/capture');
    expect(capture.photo).toMatchObject({ id: 41, name: 'IMG_000041.jpg' });
    const shown = await t.call<{ ok: boolean; pages: number; truncatedOnDisplay: boolean }>('POST', '/api/display', { json: { text: 'Hello' } });
    expect(shown).toEqual({ ok: true, cleared: false, pages: 0, truncatedOnDisplay: false });
    t.disconnect();
  });

  it('recorded Bluetooth errors become the website’s ApiError kinds', async () => {
    const sim = new SimulatedVisionX();
    sim.mtu = 185;
    sim.replies.info = fixture('ble_info.json');
    sim.replies.auth = fixture('ble_auth.json');
    sim.replies.status = fixture('ble_error_not_authenticated.json');
    sim.replies.photos = fixture('ble_error_before_and_after.json');
    const t = new BLETransport(() => fakeNavigator(sim), () => true);
    await t.connect();
    t.setCredentials(CODE);
    const auth = await t.call('GET', '/api/status').catch((e: unknown) => e);
    expect(auth).toBeInstanceOf(ApiError);
    expect(auth).toMatchObject({ kind: 'auth', status: 401, code: 'Unauthorized' });
    const bad = await t.call('GET', '/api/photos', { query: { limit: 2 } }).catch((e: unknown) => e);
    expect(bad).toMatchObject({ kind: 'device', status: 400, code: 'InvalidArgument' });
    t.disconnect();
  });

  it('every recorded HTTP error body becomes an ApiError with the firmware’s code', async () => {
    const errors = manifest().filter((m) => m.kind === 'http' && m.file.startsWith('http_error_'));
    expect(errors.length).toBeGreaterThan(10);
    for (const m of errors) {
      const status = Number(/\b([45]\d\d)\b/.exec(m.notes)?.[1]);
      expect(status, m.file).toBeGreaterThanOrEqual(400);
      const body = raw(m.file);
      const code = (JSON.parse(body) as { error: { code: string } }).error.code;
      const headers = status === 429 ? { 'Retry-After': '30' } : undefined;
      const err = await errorFromResponse(new Response(body, { status, headers }), 'device');
      expect(err.code, m.file).toBe(code);
      expect(err.status, m.file).toBe(status);
      const kind = status === 401 ? 'auth' : status === 429 ? 'locked' : code === 'NotPaired' ? 'notPaired' : code === 'Timeout' ? 'timeout' : 'device';
      expect(err.kind, m.file).toBe(kind);
      if (status === 429) expect(err.retryAfterS, m.file).toBe(30);
      expect(err.message.length, m.file).toBeGreaterThan(0);
    }
  });
});
