// @ts-check
// Gateway tests never leave this computer and its LAN, and never use the real
// macOS Keychain (VISIONX_TEST_GUARD, server/ai/credentials.js). fetch() to any other
// host (for example generativelanguage.googleapis.com) fails here, before a
// request is sent. The fake Gemini API (scripts/fake-gemini.mjs) and the mock
// device listen on 127.0.0.1.

// The real macOS Keychain is refused too (server/ai/credentials.js runSecurity).
process.env.VISIONX_TEST_GUARD = '1';

const realFetch = globalThis.fetch;

/** @param {string} host */
function local(host) {
  const h = host.replace(/^\[|\]$/g, '').toLowerCase();
  if (h === 'localhost' || h === '::1' || h.endsWith('.local')) return true;
  const m = /^(\d+)\.(\d+)\.\d+\.\d+$/.exec(h);
  if (!m) return false;
  const [a, b] = [Number(m[1]), Number(m[2])];
  return a === 127 || a === 10 || (a === 192 && b === 168) || (a === 172 && b >= 16 && b <= 31) || (a === 169 && b === 254);
}

globalThis.fetch = /** @type {typeof fetch} */ (
  async (input, init) => {
    const url = new URL(input instanceof Request ? input.url : String(input));
    if (!local(url.hostname)) throw new TypeError(`test guard: no requests outside this computer (${url.hostname})`);
    return realFetch(input, init);
  }
);
