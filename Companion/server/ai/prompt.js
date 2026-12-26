// @ts-check
// The instructions Gemini gets with the wearer's request, and the parser of
// the reply's SUMMARY line.

export const SUMMARY_MAX_CHARS = 120;

const BASE = [
  'You are the vision assistant of VisionX, camera glasses with a small 128x64 pixel display.',
  `Start your reply with exactly one line "SUMMARY: " followed by a one-sentence summary of at most ${SUMMARY_MAX_CHARS} characters, then one blank line, then the full answer.`,
  'Write the full answer in plain text without Markdown, lists or headings; be concise unless the request asks for detail.',
  'Answer in the language of the request.',
];

const WITH_IMAGES = [
  'You receive one or more images from the glasses, each introduced by a short label (the photo file name, or the video file name and the frame time), followed by the wearer\'s request.',
  'Only describe what the images show. If they do not show what is asked about, or text is not legible, say so instead of guessing.',
];

const WITH_VIDEO = [
  'Video frames are representative still images sampled in time order from a short MJPEG clip, not the whole video.',
  'The glasses record no sound, so never describe or guess audio.',
];

// Answers sent to the glasses are paged on the OLED; its 5x7 font draws
// ASCII and accented Latin letters only (other characters show as '?').
const OLED_SAFE = [
  'The answer is shown on the glasses\' small display, which pages long text and can only draw English letters,',
  'digits and basic punctuation: use only those characters (no emoji or special symbols).',
];

/** @param {{ images?: number, video?: boolean, oledSafe?: boolean }} options */
export function systemPrompt({ images = 0, video = false, oledSafe = false }) {
  return [...BASE, ...(images > 0 ? WITH_IMAGES : []), ...(video ? WITH_VIDEO : []), ...(oledSafe ? OLED_SAFE : [])].join(' ');
}

/** Length in characters (code points, so emoji and accents count once). @param {string} s */
const chars = (s) => Array.from(s).length;

/**
 * Splits the reply into the summary and the full answer. The SUMMARY line
 * is used when present, one line and at most 120 characters; otherwise the
 * summary is derived from the answer's first sentence. The answer is kept
 * whole, without the SUMMARY line.
 * @param {string} reply
 * @returns {{ summary: string, summarySource: 'model' | 'derived', answer: string }}
 */
export function parseReply(reply) {
  const text = reply.replace(/\r\n?/g, '\n').trim();
  const nl = text.indexOf('\n');
  const first = nl < 0 ? text : text.slice(0, nl);
  const m = /^[*_\s]*SUMMARY[*_\s]*:[*_\s]*(.*?)[*_\s]*$/i.exec(first);
  if (!m) return { summary: deriveSummary(text), summarySource: 'derived', answer: text };
  const candidate = m[1].trim();
  const rest = nl < 0 ? '' : text.slice(nl + 1).trim();
  const answer = rest || candidate;
  if (candidate && chars(candidate) <= SUMMARY_MAX_CHARS) return { summary: candidate, summarySource: 'model', answer };
  return { summary: deriveSummary(answer), summarySource: 'derived', answer };
}

/**
 * The first sentence, cut at a word boundary to at most 120 characters
 * (with "..." when cut).
 * @param {string} text
 */
export function deriveSummary(text) {
  const flat = text.replace(/\s+/g, ' ').trim();
  if (!flat) return '';
  const sentence = /^(.+?[.!?])(?=\s|$)/u.exec(flat)?.[1] ?? flat;
  if (chars(sentence) <= SUMMARY_MAX_CHARS) return sentence;
  const cps = Array.from(sentence).slice(0, SUMMARY_MAX_CHARS - 3);
  let cut = cps.join('');
  const space = cut.lastIndexOf(' ');
  if (space > 0) cut = cut.slice(0, space);
  return `${cut.replace(/[\s,;:.-]+$/u, '')}...`;
}
