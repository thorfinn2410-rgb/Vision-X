// Pairing codes: 24 characters from 23456789ABCDEFGHJKLMNPQRSTUVWXYZ, shown
// as XXXX-XXXX-XXXX-XXXX-XXXX-XXXX. Case and dashes do not matter.

export const PAIRING_ALPHABET = '23456789ABCDEFGHJKLMNPQRSTUVWXYZ';
export const PAIRING_LENGTH = 24;

export function normalizePairingCode(input: string): string {
  return input.replace(/[\s-]/g, '').toUpperCase();
}

export type PairingCheck = { ok: true; code: string } | { ok: false; message: string };

export function checkPairingCode(input: string): PairingCheck {
  const code = normalizePairingCode(input);
  if (!code) return { ok: false, message: 'Enter the pairing code shown on the glasses.' };
  const bad = [...code].find((c) => !PAIRING_ALPHABET.includes(c));
  if (bad) {
    const hint = bad === '0' || bad === 'O' ? ' (codes never contain 0 or O)' : bad === '1' || bad === 'I' ? ' (codes never contain 1 or I)' : '';
    return { ok: false, message: `“${bad}” is not used in pairing codes${hint}.` };
  }
  if (code.length !== PAIRING_LENGTH) {
    return { ok: false, message: `The code has ${PAIRING_LENGTH} characters; this one has ${code.length}.` };
  }
  return { ok: true, code };
}

/** "ABCD2345…" → "ABCD-2345-…" for display while typing. */
export function formatPairingCode(input: string): string {
  return normalizePairingCode(input)
    .slice(0, PAIRING_LENGTH)
    .replace(/(.{4})(?=.)/g, '$1-');
}
