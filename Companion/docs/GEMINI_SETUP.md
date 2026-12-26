# Google Gemini setup

Since 1.1, VisionX Companion uses one AI provider, **Google Gemini**. This page covers:
- getting a key;
- saving it on this computer;
- testing it;
- the models, costs and limits;
- what to do about each error.

The key stays on the computer that runs the Companion's gateway. It never reaches the browser, the glasses, a log or a job record.

## 1. Get an API key

1. Open **Google AI Studio → API keys**: https://aistudio.google.com/apikey (sign in with a Google account).
2. Press **Create API key** and choose or create a Google Cloud project. Limits and quotas belong to the **project**, not to the key.
3. Copy the key. Treat it like a password: anyone with it can use your quota and spend your credit.

Use an API key from Google AI Studio (the Gemini Developer API). A Gemini app subscription is a different product and gives no API key.

## 2. Save it in the Companion

1. On the computer running the gateway, open the website and go to **Connection & AI Settings → AI provider**. Keys can only be saved from this computer; a phone gets `403 LocalOnly`.
2. The provider shows as **Google Gemini**. Choose a **Model** (see below).
3. Paste the key into **Google Gemini API key** and press **Save key**. The field empties, and the panel then shows only **Configured, stored in …**.

**Where it is stored:**

| Where | Location |
|---|---|
| macOS (default) | login Keychain, generic password: service **`VisionX Companion AI`**, account **`gemini`** |
| other systems, or `VISIONX_CREDENTIAL_STORE=file` | `ai-credentials.json` (mode 0600) in the gateway's state folder |

**Keychain commands:**
- Keychain Access: search for `VisionX Companion AI`, then double-click the item; **Show password** asks for your macOS password.
- To print the key: `security find-generic-password -s "VisionX Companion AI" -a gemini -w`
- To remove it: `security delete-generic-password -s "VisionX Companion AI" -a gemini`. **Remove key** in Settings does the same.

**Upgrading from 1.0:**
- Settings that chose OpenAI or Claude now use Gemini, with a notice in Settings until you dismiss it.
- The old keys (accounts `openai` and `anthropic`) are **not deleted** and are no longer used. Delete them in Keychain Access if you like.
- `ANTHROPIC_API_KEY` in `.env` is ignored.

## 3. Test the connection

Press **Test connection**. The gateway sends `GET https://generativelanguage.googleapis.com/v1beta/models/{model}`, with the key in the `x-goog-api-key` header. This model lookup checks the key and the model, generates nothing and costs nothing.

The Overview's AI rows report four separate statuses:

| Status | How it is checked | States |
|---|---|---|
| **Internet** | A HEAD request to `generativelanguage.googleapis.com` without a key, every 60 s and on **Refresh**. Any HTTP answer counts as reachable. | ok, down |
| **Gemini service** | Taken from Gemini's last answer. | ok, unavailable (5xx), unreachable |
| **Key** | The same model lookup, run at startup, on demand, after a key or model change, and after any key error in a job. | ok, failed, no key, error (could not check) |
| **Current job** | The job that is running, if any. | |

A problem with the gateway or the glasses never shows as a Gemini failure.

## 4. Models

These models are listed in `server/ai/catalog.js` and were checked on 2026-12-16 against https://aistudio.google.com/docs/models.
- The Gemini 4 models list text and image modalities there.
- The Gemini 3.x models are listed as stable, but that page does not state their input types; their image support comes from the previous check (2026-12-13).

| Model | Google's description (short) |
|---|---|
| `gemini-4-hydrogen` (default) | current generation, speed and efficiency for everyday use |
| `gemini-4-neon` | current generation, fast, frontier-level |
| `gemini-4-carbon` | current generation, strongest reasoning; slower and dearer |
| `gemini-3.8-flash` | previous generation, stable |
| `gemini-3.6-flash` | previous generation, stable |
| `gemini-3.5-flash-lite` | fastest and most cost-effective |

`gemini-4-argon` is deprecated, and Google routes it to `gemini-4-carbon`. A saved `gemini-4-argon` is moved to `gemini-4-carbon`, with a notice.

When Google retires a model, the job fails with "model not available". Choose another model, and update `catalog.js`.

## 5. Costs and limits

**Billing.** Requests are billed by Google to the key's project, by tokens (images count as input tokens). For current prices and your free-tier allowance, see Google AI Studio (usage and billing). The Companion sends a request only:
- when you confirm a Prompt Studio run or rerun; or
- on a long press of the glasses' encoder, while automatic answers are on (the default; `autoAnswer` in `POST /gateway/background/settings`).

**Google's limits** (https://aistudio.google.com/docs/rate-limits):
- Requests and tokens per minute, and requests per day, apply **per project**.
- The daily quota resets at midnight Pacific time.
- Spend limits are checked over a rolling 10-minute window and also answer `429 RESOURCE_EXHAUSTED`.

**What the Companion sends per request:**
- Up to 6 photos and 12 video frames, so at most 18 images.
  - The default is the latest 3 photos and 8 frames of the latest video.
  - Video frames are still images sampled in time order; there is no sound.
- At most **18 MB** per request. Google's limit for inline images is 20 MB, and a larger request is refused before anything is sent.
- `thinkingLevel: LOW` and `maxOutputTokens: 8192`.
- Prompts of up to 4000 characters.
- An analysis timeout of 90 s by default, adjustable from 30 to 180 s.

**Retries.** At most one, and only:
- when Gemini answers 503 or 504 (overloaded); or
- on a 429 that asks for a wait of 10 s or less.

A rejected key, missing permission, an exhausted quota or an invalid request is never retried.

**Privacy.** Google's terms decide what Google keeps. On the free tier, Google may use prompts and images to improve its products.

## 6. Troubleshooting

The website shows the error in AI History. The glasses show a short text with the request's id, which also clears their "Already analysing" guard.

| OLED text | Error code (HTTP) | Meaning | What to do |
|---|---|---|---|
| AI error: no API key on the computer | `AiNotConfigured` | No key is saved. | Save one (section 2). |
| AI error: key rejected | `AiAuthFailed` (400 `API_KEY_INVALID`, 401) | The key is wrong, deleted or expired. | Create a new key in AI Studio and save it. |
| AI error: access denied | `AiPermissionDenied` (403) | The key lacks permission. Or the project is restricted, needs verification or billing, or the key was reported as leaked. | Check the project in AI Studio. A leaked key must be replaced. |
| AI error: model not available | `AiModelNotFound` (404) | The model is retired or not available to this key. | Choose another model and run Test connection. |
| AI error: rate limited, try later | `AiRateLimited` (429) | Too many requests per minute, or a spend limit (rolling 10 minutes). | Wait a minute. A short wait asked by Google is retried once automatically. |
| AI error: quota used up | `AiQuotaExceeded` (429 daily quota, 402 prepaid credit) | The daily quota or prepaid credit is used up. | Wait for the reset (midnight Pacific) or add credit. Retrying sooner does not help. |
| AI error: service unavailable | `AiUnavailable` (502/503), `AiServerError` (500) | Gemini is overloaded or failed. | 503 is retried once; try again later. |
| AI error: no answer in time | `AiTimeout`, `AiProviderTimeout` (504) | No answer within the analysis timeout. | Try again, send fewer images, or raise the timeout in Settings. |
| AI error: no internet on computer | `AiUnreachable` | The computer cannot reach Google. | Check the computer's internet. The Internet status shows it. |
| AI error: request blocked | `AiBlocked` (`SAFETY`, `RECITATION`, `PROHIBITED_CONTENT`, ...) | Google's safety or recitation filters stopped the answer. | Change the prompt or the photo. |
| AI error: answer cut off | `AiCutOff` (`MAX_TOKENS` with no text) | The output limit was reached before any answer text. | Ask for a shorter answer. An answer that was only cut short is kept, marked "cut off". |
| No answer received | `AiEmpty` | Gemini returned no text. | Try again. |
| AI error: media too large | `AiTooLarge` | The request would be over 18 MB. | Use fewer photos or frames. |
| AI error: request failed | `AiBadRequest` (400) | The request was refused as invalid, for example billing is disabled for a feature. | Check the job's error message; then check the project's billing. |
| AI error: no photo or video synced | `NoMedia` | Nothing usable is in the Mac library. | Take a photo and wait for it to sync. |
| AI error: media not synced in time | `Timeout` | The glasses' newest file did not download in time. | Check the Wi-Fi; raise the media wait in Settings. |
| AI error: media damaged | `MediaDamaged`, `CorruptVideo` | The file is damaged on the microSD card. | Take another photo or video. |
| Already analysing | | A glasses request is already running. | Wait for its answer, or cancel it in AI History. |
| AI answers are off on the computer | `AutoAnswerOff` | Automatic answers are turned off. | Turn them on again: `POST /gateway/background/settings {"autoAnswer": true}`. |

Google's own error texts are never shown, because some quote part of the key.

**The answer did not reach the glasses** (state `deliveryFailed`). The answer is kept. Open it in **AI History** and press **Send to glasses again** (`POST /ai/jobs/:id/resend`).
