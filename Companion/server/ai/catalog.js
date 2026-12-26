// @ts-check
// The AI provider and models the website offers: Google Gemini only.
//
// Model identifiers were checked on 2026-12-16 against Google's official
// Gemini API documentation (previously 2026-12-13):
//   models    https://aistudio.google.com/docs/models   (ai.google.dev/gemini-api/docs/models redirects here)
//   requests  https://aistudio.google.com/api-reference/generate-content
// The Gemini 4 models list Text and Image modalities there. The Gemini 3.x
// models are listed as Stable, but the overview page does not state their
// input types: their image input is kept from the 2026-12-13 catalog and is
// not re-verified (Test connection checks availability, not modalities).
// Google retires models: when a listed one is refused as unknown
// (404), update this file from the pages above. "Test connection" asks
// Google whether the selected model is available to the saved key.

/**
 * @typedef {'gemini'} ProviderId
 * @typedef {{ id: string, label: string, note: string }} ModelInfo
 * @typedef {{
 *   id: ProviderId, label: string, company: string, keyPage: string,
 *   defaultModel: string, models: ModelInfo[],
 * }} ProviderInfo
 */

export const CATALOG_CHECKED = '2026-12-16';

/** @type {ProviderInfo} */
export const GEMINI = {
  id: 'gemini',
  label: 'Google Gemini',
  company: 'Google',
  keyPage: 'https://aistudio.google.com/apikey',
  defaultModel: 'gemini-4-hydrogen',
  models: [
    { id: 'gemini-4-hydrogen', label: 'Gemini 4 Hydrogen', note: 'current generation, speed and efficiency for everyday use (recommended)' },
    { id: 'gemini-4-neon', label: 'Gemini 4 Neon', note: 'current generation, fast frontier-level model' },
    { id: 'gemini-4-carbon', label: 'Gemini 4 Carbon', note: 'current generation, strongest reasoning' },
    { id: 'gemini-3.8-flash', label: 'Gemini 3.8 Flash', note: 'stable, previous generation' },
    { id: 'gemini-3.6-flash', label: 'Gemini 3.6 Flash', note: 'stable, previous generation' },
    { id: 'gemini-3.5-flash-lite', label: 'Gemini 3.5 Flash-Lite', note: 'stable, fastest and most cost-effective' },
  ],
};

/** @type {Record<ProviderId, ProviderInfo>} */
export const PROVIDERS = { gemini: GEMINI };

/** Providers of earlier releases, removed in 1.1 (their saved settings move to Gemini, with a notice). */
export const REMOVED_PROVIDERS = /** @type {Record<string, string>} */ ({ openai: 'OpenAI', anthropic: 'Anthropic Claude' });

/**
 * Models this website offered earlier that Google no longer lists, with the
 * listed successor. A saved selection of one is moved to the successor on
 * start, and the website shows a notice: never silently.
 * @type {Record<string, string>}
 */
export const RETIRED_MODELS = {
  'gemini-4-argon': 'gemini-4-carbon', // deprecated; Google routes it to gemini-4-carbon
};

/** @param {unknown} id @returns {id is ProviderId} */
export function isProvider(id) {
  return id === 'gemini';
}

/** @param {unknown} model @returns {model is string} */
export function isModel(model) {
  return typeof model === 'string' && GEMINI.models.some((m) => m.id === model);
}
