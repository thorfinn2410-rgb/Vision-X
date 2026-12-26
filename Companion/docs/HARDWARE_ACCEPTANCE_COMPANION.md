# Hardware acceptance: Companion with the real glasses

These checks prove the Companion works with real VisionX glasses (firmware 1.5.0) on a real Wi-Fi network. They follow the firmware's own checklist (`~/Documents/VisionX-ESP32/docs/HARDWARE.md`), so the firmware side is assumed to pass already.

For each check, record **PASS / FAIL / SKIPPED**, the time, and anything unexpected. Use the log of the run (`npm start` output, or `~/Library/Logs/VisionX Companion/gateway.log`) as evidence.

> **Check 5 is billed.** It sends real photos to Google Gemini with the user's own key. Do it only with the user's explicit consent for this run. Every other check works without a Gemini key, or with the key removed.

## Preparation

- The Mac and the glasses are on the same Wi-Fi network.
- The Companion is built and running: `npm run build && npm start`, then open http://localhost:8000. See [START.md](START.md).
- The glasses have a microSD card with at least 3 photos and 1 video.
- Run the read-only check first. All automatic checks must pass:

  ```sh
  node scripts/hw-acceptance.mjs    # it asks for the pairing code without echo
  ```

  It changes nothing on the glasses. Keep its report (it prints where it saved it).

## Checks

### 1. Pairing from the website

1. Go to **Connection & AI Settings → Pairing**. Enter `visionx.local` (or the IP address) and press **Connect**.
   - **Expected:** the pairing code field appears. The page names the firmware.
2. Press **Show code on glasses**.
   - **Expected:** the OLED shows the 24-character pairing code for about 60 s.
   - **Expected:** the website says "The glasses show the pairing code on the OLED now".
   - **Expected:** pressing again within 15 s is refused with a countdown (429 Retry-After).
3. Type one wrong code and press **Pair**.
   - **Expected:** "The pairing code was not accepted."
4. Type the right code and press **Pair**, with **Remember on this computer** on.
   - **Expected:** **Connected**, and the Overview shows **Live events on**.
   - **Expected:** the Pairing panel says "Yes, for visionx.local…".
   - **Expected:** the address bar and the browser storage do not contain the code.
5. Close the browser and open http://localhost:8000 again.
   - **Expected:** still paired, without asking for the code.

### 2. Automatic sync after a double tap (with timing)

1. Open **Media Library**. Note the newest photo.
2. Double-tap the touch pad on the glasses. Start a stopwatch at the second tap.
   - **Expected (OLED):** `Photo saved` / `IMG_nnnnnn.jpg` after about 0.3 s.
3. Watch the Media Library. Stop the stopwatch when the new photo shows a thumbnail and its state is synced.
   - **Expected:** within **10 s** on a normal home Wi-Fi network (a photo is about 50 KB). Record the actual time.
   - **Expected:** the log shows `library: IMG_nnnnnn.jpg copied and verified (… bytes, CRC-32 ok)`.
4. Hold the touch pad 1 s, wait about 10 s, then hold 1 s again to stop. This records a video.
   - **Expected:** `Video saved` / `VID_nnnnnn.avi` on the OLED.
   - **Expected:** the video appears in the Media Library and its frames play in the viewer. Record the time from `Video saved` to synced.
5. Triple-tap, then tap 4 to 6 times quickly.
   - **Expected:** no new photo or video appears in the Media Library.

### 3. Integrity

1. Open the new photo from check 2.
   - **Expected:** the viewer shows the size and the CRC-32.
   - **Expected:** the CRC-32 matches the one `hw-acceptance.mjs` printed for the same file, if it was the newest then.
2. Open the new video.
   - **Expected:** the frame count, resolution and duration match the glasses' listing.
3. Look at **Overview → Sync**.
   - **Expected:** **Damaged on card 0** and **Failed 0**.
4. In **Media Library**, turn on **Damaged only**.
   - **Expected:** nothing is listed, unless the card really holds a damaged file. If it does, record the reason shown.

### 4. Wrong glasses (needs a second pair of VisionX glasses; otherwise SKIPPED)

1. With pair A paired and remembered at `visionx.local`, switch A off and switch pair B on. B is on the same network and also answers as `visionx.local`.
   - **Expected (Overview, Glasses row):** "Wrong glasses: visionx.local answers as vx-…(B), but vx-…(A) is paired. The pairing code is not sent to them."
   - **Expected:** the Pairing panel explains the same.
   - **Expected:** sync shows paused, and nothing is downloaded from B.
   - **Expected:** B's USB console log shows no wrong-code attempt from the Mac. The Companion checks `GET /api/info` before it sends a code.
2. Switch B off and A on again.
   - **Expected:** the Companion reconnects to A by itself within about 30 s, and **Live events on** returns.

### 5. AI request from an encoder long press (real key: billed, needs the user's consent)

1. With the user's consent, save the key in **Connection & AI Settings → AI provider** and press **Test connection**.
   - **Expected:** "Connected: Google Gemini accepted the key".
   - **Expected:** the Overview **API key** row says **Accepted**.
2. Check that **Answers on the glasses** is on.
3. Long-press the encoder (about 1 s).
   - **Expected (OLED):** `AI request sent` / `Analyzing recent` / `media...`.
   - **Expected (AI History, Source = glasses):** a job appears and goes through queued → waiting for media → running → delivering → done. Record the total time.
4. Long-press again while the job runs.
   - **Expected:** `Already analysing` on the OLED, and no second job.

### 6. Summary first, then the full answer on the OLED

Continue from check 5.

- **Expected:** the OLED first shows a page with `Summary` and the one-sentence summary. The summary is padded to whole pages.
- **Expected:** then a page starting `Full answer`, followed by the answer.
- **Expected:** the text matches the summary and answer shown in **AI History → Job details**. Characters the OLED font cannot draw show as `?`, and the job notes how many.

### 7. Paging to the last page

Ask a question that gives a long answer, for example by editing the active prompt in Prompt Studio to ask for a detailed description. The answer must have more than 7 pages; the job details show the page count.

1. Turn the encoder clockwise one detent at a time.
   - **Expected:** the page indicator `-- N/T --` counts up. `^` appears after page 1.
2. Keep turning past page 7.
   - **Expected:** the next window appears within about 1 s. The log shows no `page … not delivered` line.
3. Continue to the last page.
   - **Expected:** `v` disappears on the last page, and the last words match the end of the answer in AI History.
4. Turn back.
   - **Expected:** the previous windows return, back to page 1.

### 8. Send to glasses again (re-send)

1. In **AI History**, open the job from check 5 and press **Send to glasses again**.
   - **Expected:** the OLED shows the answer again from the `Summary` page.
   - **Expected:** no new Gemini request is made (the job count does not change).
2. If an answer ever ends as **Answered, not shown on the glasses**, for example because the glasses were off during delivery: switch the glasses on and press **Send to glasses again**.
   - **Expected:** the answer appears, and the job then says "shown on the glasses".

### 9. Companion restart during a sync

1. Record a 30 s video: hold the touch pad 1 s and let it stop by itself. The file is several MB.
2. When `Video saved` appears, watch **Media Library**. While the new video shows as downloading, stop the gateway with **Ctrl+C**.
   - **Expected (log):** `library: VID_nnnnnn.avi paused at <n> of <size> bytes (the gateway stops)`.
3. Start it again with `npm start`.
   - **Expected:** it reconnects by itself, without asking for the code.
   - **Expected (log):** `library: VID_nnnnnn.avi: resuming at byte <n> of <size>`, then `copied and verified (… CRC-32 ok)`.
   - **Expected:** the video plays, and appears only once in the Media Library.
4. Optional: stop the gateway while an AI job runs (check 5), then start it.
   - **Expected:** the job is listed as **failed (Interrupted)**, not re-run and not shown as finished.
   - **Expected:** the next long press works. The glasses release "Already analysing" when the gateway disconnects, or after 120 s.

## After the checks

- Remove the Gemini key if the user does not want it kept: **AI provider → Remove key**.
- Delete any test photos and videos only on the glasses' card, if the user wants that. The Companion never deletes from the card.
- Store the `hw-acceptance` report and this checklist's results with the date and firmware version.
