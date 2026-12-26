import { describe, expect, it } from 'vitest';
import { errorFromResponse } from '../api/errors';
import { formatBytes, truncateUtf8, utf8Length } from './format';
import { checkPairingCode, formatPairingCode, normalizePairingCode } from './pairing';

describe('pairing codes', () => {
  it('normalizes case, spaces and dashes', () => {
    expect(normalizePairingCode('abcd-2345 efgh')).toBe('ABCD2345EFGH');
    expect(formatPairingCode('abcd2345efgh6789jklmnpqr')).toBe('ABCD-2345-EFGH-6789-JKLM-NPQR');
  });

  it('checks alphabet and length with helpful messages', () => {
    expect(checkPairingCode('ABCD-2345-EFGH-6789-JKLM-NPQR')).toEqual({ ok: true, code: 'ABCD2345EFGH6789JKLMNPQR' });
    expect(checkPairingCode('ABCD')).toMatchObject({ ok: false, message: expect.stringContaining('24 characters') });
    expect(checkPairingCode('ABC0')).toMatchObject({ ok: false, message: expect.stringContaining('0 or O') });
    expect(checkPairingCode('')).toMatchObject({ ok: false });
  });
});

describe('formatting', () => {
  it('formats bytes', () => {
    expect(formatBytes(512)).toBe('512 B');
    expect(formatBytes(48211)).toBe('47 KB');
    expect(formatBytes(31914983424)).toBe('30 GB');
    expect(formatBytes(null)).toBe('unknown');
  });

  it('truncates UTF-8 without splitting characters', () => {
    const text = 'नमस्ते '.repeat(40);
    const { text: out, cut } = truncateUtf8(text, 480);
    expect(cut).toBe(true);
    expect(utf8Length(out)).toBeLessThanOrEqual(480);
    expect(out.endsWith('...')).toBe(true);
    expect(truncateUtf8('short', 480)).toEqual({ text: 'short', cut: false });
  });
});

describe('error mapping', () => {
  const res = (status: number, code: string, headers: Record<string, string> = {}) =>
    new Response(JSON.stringify({ error: { code, message: 'device message' } }), { status, headers });

  it('distinguishes wrong codes, lockouts and device states', async () => {
    expect((await errorFromResponse(res(401, 'Unauthorized'), 'device')).kind).toBe('auth');
    const locked = await errorFromResponse(res(429, 'TooManyAttempts', { 'Retry-After': '60' }), 'device');
    expect(locked.kind).toBe('locked');
    expect(locked.retryAfterS).toBe(60);
    expect((await errorFromResponse(res(503, 'StorageNotReady'), 'device')).message).toMatch(/microSD/);
    expect((await errorFromResponse(res(507, 'StorageFull'), 'device')).message).toMatch(/full/);
    expect((await errorFromResponse(res(502, 'DeviceUnreachable'), 'device')).kind).toBe('unreachable');
    expect((await errorFromResponse(res(503, 'AiNotConfigured'), 'ai')).kind).toBe('ai');
  });
});
