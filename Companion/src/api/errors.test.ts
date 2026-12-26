// Error wording for fetch failures. fetch is MOCKED: no server is started.
import { afterEach, describe, expect, it, vi } from 'vitest';
import { describeNetworkFailure, GATEWAY_DOWN_MESSAGE, networkError } from './errors';

afterEach(() => vi.unstubAllGlobals());

const healthy = () => vi.stubGlobal('fetch', vi.fn(async () => new Response('{"ok":true}', { status: 200 })));
const down = () =>
  vi.stubGlobal(
    'fetch',
    vi.fn(async () => {
      throw new TypeError('Failed to fetch');
    }),
  );

describe('describeNetworkFailure', () => {
  it('says the transfer was interrupted when the local server still answers /gateway/health', async () => {
    healthy();
    const e = await describeNetworkFailure(new TypeError('Failed to fetch'), 'The glasses', 'device');
    expect(e.code).toBe('TransferInterrupted');
    expect(e.message).toMatch(/local server is running/);
    expect(e.message).not.toMatch(/npm start/);
    expect((fetch as unknown as ReturnType<typeof vi.fn>).mock.calls[0][0]).toBe('/gateway/health');

    const g = await describeNetworkFailure(new TypeError('Failed to fetch'), 'The local server', 'gateway');
    expect(g.code).toBe('TransferInterrupted');
    expect(g.message).toMatch(/interrupted, although the local server is running/);
  });

  it('says the local server is not running only when /gateway/health fails too', async () => {
    down();
    const e = await describeNetworkFailure(new TypeError('Failed to fetch'), 'The glasses', 'device');
    expect(e.code).toBe('GatewayUnreachable');
    expect(e.message).toBe(GATEWAY_DOWN_MESSAGE);
  });

  it('counts any HTTP answer from /gateway/health as a running server', async () => {
    vi.stubGlobal('fetch', vi.fn(async () => new Response('', { status: 503 })));
    expect((await describeNetworkFailure(new TypeError('x'), 'The glasses', 'device')).code).toBe('TransferInterrupted');
  });

  it('reports an AbortError as cancelled and a TimeoutError as a timeout, without probing', async () => {
    const probe = vi.fn();
    vi.stubGlobal('fetch', probe);
    expect((await describeNetworkFailure(new DOMException('Aborted', 'AbortError'), 'The glasses', 'device')).code).toBe('Cancelled');
    expect((await describeNetworkFailure(new DOMException('Timeout', 'TimeoutError'), 'The glasses', 'device')).code).toBe('ClientTimeout');
    expect(probe).not.toHaveBeenCalled();
    expect(networkError(new TypeError('x'), 'The glasses').code).toBe('NetworkError');
  });
});
