export function formatBytes(bytes: number | null | undefined): string {
  if (bytes === null || bytes === undefined || !Number.isFinite(bytes)) return 'unknown';
  if (bytes < 1024) return `${bytes} B`;
  const units = ['KB', 'MB', 'GB', 'TB'];
  let value = bytes / 1024;
  let unit = 0;
  while (value >= 1024 && unit < units.length - 1) {
    value /= 1024;
    unit += 1;
  }
  return `${value < 10 ? value.toFixed(1) : Math.round(value)} ${units[unit]}`;
}

export function formatDuration(ms: number | null | undefined): string {
  if (ms === null || ms === undefined || !Number.isFinite(ms)) return 'unknown';
  const s = Math.round(ms / 1000);
  if (s < 60) return `${s} s`;
  const m = Math.floor(s / 60);
  if (m < 60) return `${m} min ${s % 60} s`;
  const h = Math.floor(m / 60);
  if (h < 24) return `${h} h ${m % 60} min`;
  return `${Math.floor(h / 24)} d ${h % 24} h`;
}

/** Seconds with one decimal, for video lengths. */
export function formatSeconds(ms: number): string {
  return `${(ms / 1000).toFixed(1)} s`;
}

export function formatHex(value: number | null | undefined): string {
  if (value === null || value === undefined) return 'unknown';
  return `0x${value.toString(16).toUpperCase().padStart(2, '0')}`;
}

export function utf8Length(text: string): number {
  return new TextEncoder().encode(text).length;
}

/** Cuts text to at most `maxBytes` of UTF-8 without splitting a character, preferring a word boundary. */
export function truncateUtf8(text: string, maxBytes: number): { text: string; cut: boolean } {
  if (utf8Length(text) <= maxBytes) return { text, cut: false };
  const ellipsis = '...';
  const budget = maxBytes - ellipsis.length;
  let out = '';
  let used = 0;
  for (const ch of text) {
    const n = utf8Length(ch);
    if (used + n > budget) break;
    out += ch;
    used += n;
  }
  const space = out.lastIndexOf(' ');
  if (space > out.length * 0.6) out = out.slice(0, space);
  return { text: out.trimEnd() + ellipsis, cut: true };
}

/** How long ago `at` was, against `now` (both ms; pass the server's clock for server times). */
export function ago(now: number, at: number | null | undefined): string {
  if (at === null || at === undefined || !Number.isFinite(at)) return 'never';
  const ms = Math.max(0, now - at);
  return ms < 1500 ? 'just now' : `${formatDuration(ms)} ago`;
}
