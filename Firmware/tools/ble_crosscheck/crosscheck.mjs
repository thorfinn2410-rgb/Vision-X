// VXB2 cross-check, website side: the companion's src/transport/ble/framing.ts
// behind the same line protocol as crosscheck.cpp. Usage:
//   node --experimental-transform-types crosscheck.mjs <path/to/framing.ts>
import { createInterface } from 'node:readline';
import { pathToFileURL } from 'node:url';

const { buildFrames, Reassembler } = await import(pathToFileURL(process.argv[2]).href);
const CAPACITY = 4096;
const r = new Reassembler(CAPACITY);
const fromHex = (s) => Uint8Array.from((s.match(/../g) ?? []).map((b) => parseInt(b, 16)));
const toHex = (a) => Array.from(a, (b) => b.toString(16).padStart(2, '0')).join('');
const out = [];
for await (const line of createInterface({ input: process.stdin, crlfDelay: Infinity })) {
  const [cmd, ...args] = line.split(' ');
  if (cmd === 'E') {
    const frames = buildFrames(fromHex(args[2] ?? ''), Number(args[0]), Number(args[1]));
    out.push(frames.length === 0 ? '-' : frames.map(toHex).join(' '));
  } else if (cmd === 'F') {
    const res = r.feed(fromHex(args[0] ?? ''));
    out.push(res === 'message' ? `${res}:${toHex(r.message)}` : res);
  } else if (cmd === 'A') {
    r.abandon();
    out.push('ok');
  } else if (cmd === 'R') {
    r.reset();
    out.push('ok');
  }
}
process.stdout.write(out.join('\n') + '\n');
