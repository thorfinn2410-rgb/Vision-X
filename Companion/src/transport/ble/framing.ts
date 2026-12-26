// VXB2 framing (framing version 2), the same rules as the firmware's
// lib/BleLink/BleFraming (both tested with the same vectors). One GATT write
// or notification carries one frame:
//
//   byte 0     (version << 4) | flags   version 2; bit 0 START, bit 1 END; bits 2-3 reserved (0)
//   byte 1     message counter          the same in every frame of one message
//   bytes 2-3  fragment index           big-endian; 0 in the START frame, then +1 per frame
//   4..n       payload                  at least 1 byte
//
// The receiver drops a partial message on a missing, repeated or out-of-order
// fragment, and quietly discards that message's later frames until the next
// START. Version 1 (no fragment index) is refused: it cannot show a lost
// middle frame.

export const FRAME_VERSION = 2;
export const FLAG_START = 0x01;
export const FLAG_END = 0x02;
export const HEADER_SIZE = 4;
export const MAX_FRAGMENTS = 65536;
/** Largest frame (one ATT attribute value), header included. */
export const MAX_FRAME = 512;

export type FeedResult =
  | 'partial'
  | 'message'
  | 'badHeader'
  | 'badVersion'
  | 'outOfSequence'
  | 'missing'
  | 'duplicate'
  | 'tooLarge'
  | 'discarded';

/** The largest frame for a negotiated ATT MTU (the firmware's maxFrameForMtu). */
export function maxFrameForMtu(mtu: number): number {
  if (!(mtu >= 23)) return 20;
  return Math.min(MAX_FRAME, mtu - 3);
}

export function frameCount(messageLength: number, maxFrame: number): number {
  if (messageLength === 0 || maxFrame <= HEADER_SIZE) return 0;
  const count = Math.ceil(messageLength / (maxFrame - HEADER_SIZE));
  return count <= MAX_FRAGMENTS ? count : 0;
}

/** Splits a message into frames of at most maxFrame bytes. */
export function buildFrames(message: Uint8Array, maxFrame: number, counter: number): Uint8Array<ArrayBuffer>[] {
  const count = frameCount(message.length, maxFrame);
  const payload = maxFrame - HEADER_SIZE;
  const frames: Uint8Array<ArrayBuffer>[] = [];
  for (let i = 0; i < count; i++) {
    const part = message.subarray(i * payload, Math.min(message.length, (i + 1) * payload));
    const frame = new Uint8Array(HEADER_SIZE + part.length);
    let flags = 0;
    if (i === 0) flags |= FLAG_START;
    if (i === count - 1) flags |= FLAG_END;
    frame[0] = (FRAME_VERSION << 4) | flags;
    frame[1] = counter & 0xff;
    frame[2] = (i >> 8) & 0xff;
    frame[3] = i & 0xff;
    frame.set(part, HEADER_SIZE);
    frames.push(frame);
  }
  return frames;
}

export class Reassembler {
  private parts: Uint8Array[] = [];
  private length = 0;
  private active = false;
  private counter = 0;
  private nextIndex = 0;
  private discarding = false;
  private discardCounter = 0;
  message: Uint8Array | null = null;

  constructor(private readonly capacity: number) {}

  get inProgress(): boolean {
    return this.active;
  }

  /** Forgets everything, including which message was dropped. */
  reset(): void {
    this.parts = [];
    this.length = 0;
    this.active = false;
    this.nextIndex = 0;
    this.discarding = false;
  }

  /** Drops the partial message; its later frames are discarded. */
  abandon(): void {
    const wasActive = this.active;
    const counter = this.counter;
    this.reset();
    if (wasActive) {
      this.discarding = true;
      this.discardCounter = counter;
    }
  }

  private drop(why: FeedResult, counter: number): FeedResult {
    this.reset();
    this.discarding = true;
    this.discardCounter = counter;
    return why;
  }

  feed(frame: Uint8Array): FeedResult {
    if (frame.length === 0) {
      this.abandon();
      return 'badHeader';
    }
    const head = frame[0];
    if (head >> 4 !== FRAME_VERSION) {
      this.abandon();
      return 'badVersion';
    }
    if (frame.length < HEADER_SIZE + 1 || (head & 0x0c) !== 0) {
      this.abandon();
      return 'badHeader';
    }
    const start = (head & FLAG_START) !== 0;
    const end = (head & FLAG_END) !== 0;
    const counter = frame[1];
    const index = (frame[2] << 8) | frame[3];
    if (start) {
      if (index !== 0) {
        this.abandon();
        return 'badHeader';
      }
      if (this.active && counter === this.counter) return this.drop('duplicate', counter);
      this.reset();
      this.active = true;
      this.counter = counter;
    } else if (!this.active) {
      if (this.discarding && counter === this.discardCounter) return 'discarded';
      this.discarding = true; // its START is missing: the rest of it is discarded quietly
      this.discardCounter = counter;
      return 'outOfSequence';
    } else if (counter !== this.counter) {
      this.abandon();
      return 'outOfSequence';
    } else if (index > this.nextIndex) {
      return this.drop('missing', counter);
    } else if (index < this.nextIndex) {
      return this.drop('duplicate', counter);
    }
    const payload = frame.subarray(HEADER_SIZE);
    if (this.length + payload.length > this.capacity) return this.drop('tooLarge', counter);
    this.parts.push(payload.slice());
    this.length += payload.length;
    this.nextIndex++;
    if (!end) return 'partial';
    const message = new Uint8Array(this.length);
    let at = 0;
    for (const p of this.parts) {
      message.set(p, at);
      at += p.length;
    }
    this.message = message;
    this.active = false;
    this.parts = [];
    this.length = 0;
    this.nextIndex = 0;
    return 'message';
  }
}
