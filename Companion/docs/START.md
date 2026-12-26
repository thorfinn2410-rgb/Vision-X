# Getting started with the VisionX Companion

The Companion has two parts that run on your Mac:

- a local server (the **gateway**);
- a website you open in a browser.

The gateway talks to the glasses over Wi-Fi. It keeps a copy of their photos and videos, and it answers the glasses' AI requests with Google Gemini. It also shows those answers on the OLED. More detail is in the [README](../README.md).

## 1. Install

You need:

- **Node.js 20.19 or newer.** Check with `node --version`. Install it from https://nodejs.org if needed.
- **The glasses with firmware 1.5.0**, on the same Wi-Fi network as the Mac.

```sh
cd ~/Documents/VisionX_V1_Companion
npm install
cp .env.example .env     # the defaults are fine for use on this Mac only
npm run build            # builds the website into dist/
```

## 2. Start

```sh
npm start
```

Open http://localhost:8000. The server runs until you stop it (section 9).

To start the gateway automatically when you log in, see section 9.

## 3. First pairing

1. Switch the glasses on and wait until the OLED shows they are on Wi-Fi.
2. Go to **Overview → Connect the glasses**, or **Connection & AI Settings → Pairing**.
3. Enter the address and press **Connect**. Use `visionx.local`, or the IP address the glasses show.
4. Press **Show code on glasses**. The OLED shows the pairing code for 60 s. You can also long-press the touch pad, or type `auth show` on the USB console.
5. Type the code and press **Pair**.
   - Keep **Remember on this computer** on (the default). The gateway then keeps working with the browser closed.
   - It stores the code in the macOS Keychain.
6. The status pill shows **Connected**, and the Overview shows **Live events on**.

After 5 wrong codes, the glasses refuse codes for a while (30 s, doubling each time).

Each gateway is paired with one pair of glasses. If other glasses answer at the remembered address, the Overview says **Wrong glasses**, and the gateway does not send them the code.

## 4. Add the Gemini key

1. Get a key from Google AI Studio. [GEMINI_SETUP.md](GEMINI_SETUP.md) explains the steps, the costs and the limits.
2. Go to **Connection & AI Settings → AI provider**, paste the key and press **Save key**.
3. Press **Test connection**. You should see **Connected: Google Gemini accepted the key**.

Where the key is kept:

- **In the macOS Keychain:** service `VisionX Companion AI`, account `gemini`.
- **Never** in the browser, in Git or in any log.

Every Gemini request is billed to your Google account. The first request from Prompt Studio asks for confirmation.

From now on, a **long press of the encoder** asks for an analysis of the newest photo and video. The OLED first shows a one-sentence summary, then the full answer. Turn the encoder to page through it. Answers that did not reach the OLED can be sent again with **AI History → Send to glasses again**.

## 5. Use it from a phone (LAN and HTTPS)

**Over plain HTTP:**

1. In `.env`, set `VISIONX_ACCESS=lan` and restart the gateway.
2. Go to **Connection & AI Settings → Open on your phone**. It shows the address and a QR code. Scan it with a phone on the same Wi-Fi.
3. Enter the glasses' pairing code on the phone too.

LAN mode only accepts connections from this Mac and private network addresses. Never forward the port on your router.

**HTTPS** (needed for Bluetooth and "install as app" on a phone, and so the pairing code is encrypted on the Wi-Fi):

```sh
npm run cert             # a local certificate authority and a certificate for this Mac
# then in .env: VISIONX_HTTPS=1 and VISIONX_ACCESS=lan, and restart
```

1. Install the certificate authority on the phone **once**. Open `http://<Mac's LAN IP>:8000/gateway/ca.crt`, then trust it:
   - iPhone: **Settings → General → VPN & Device Management**, then **About → Certificate Trust Settings**.
   - Android: **Encryption & credentials → Install a certificate → CA certificate**.
2. The QR code now points to `https://<Mac's LAN IP>:8443/`.
3. Run `npm run cert` again if the Mac's LAN address changes. The phone keeps trusting the same authority.

## 6. Where the data lives

Everything stays on this Mac. The **state folder** is `~/Library/Application Support/VisionX Companion/`, or `VISIONX_STATE_DIR` if set.

| What | Where |
|---|---|
| Photos and videos (the Mac's copy) | `Media/` in the state folder (or `VISIONX_LIBRARY_DIR`); index in `library.json` |
| AI history (prompt, media, answer, timings; last 200 jobs) | `jobs.json` |
| Prompts, the manual media selection, AI settings | `prompts.json`, `selection.json`, `ai-settings.json` |
| Pairing (address and deviceId; the code itself is in the Keychain) | `pairing.json`, and `settings.json` for the background settings |
| Gemini key and pairing code | macOS Keychain (`VisionX Companion AI`) |
| Hardware acceptance reports | `hw-acceptance/` |
| Logs when started at login | `~/Library/Logs/VisionX Companion/gateway.log` |

**The microSD card in the glasses is always the original.** The Companion never deletes anything from it. Removing a Mac copy in the Media Library only removes the copy, and it can be downloaded again.

## 7. Backups

- **What to back up:** the state folder. It holds the library, the history and the prompts.
- **Time Machine** includes it by default.
- **Manual backup:** stop the gateway first (section 9) so no file is being written. Then copy the whole folder:

  ```sh
  ditto "$HOME/Library/Application Support/VisionX Companion" "/Volumes/Backup/VisionX Companion $(date +%F)"
  ```

- **Not in this folder:** the Keychain entries (the Gemini key and the pairing code). After a restore onto another Mac:
  1. Save the key again.
  2. Pair again.
- **Restoring:**
  1. Stop the gateway.
  2. Put the folder back.
  3. Start the gateway again.

## 8. Checking it works with the real glasses

- **Read-only check:** `node scripts/hw-acceptance.mjs` checks the glasses and changes nothing on them. Add `--guided` to walk through the touch, encoder and OLED steps. See the README's "Hardware acceptance script".
- **Full acceptance with the website:** [HARDWARE_ACCEPTANCE_COMPANION.md](HARDWARE_ACCEPTANCE_COMPANION.md).

## 9. Stop, and start at login

- **Started with `npm start`:** press **Ctrl+C** in its terminal. Jobs that were running are kept in the history as "interrupted", never as finished.
- **Start at login:** `npm run build && npm run launchagent:install`.
  - This copies the gateway to `~/Library/Application Support/VisionX Companion/app` and installs `~/Library/LaunchAgents/com.visionx.companion.plist`.
  - Run it again after each `npm run build` or `.env` change.
- **Stop the login agent for now:** `launchctl bootout gui/$(id -u)/com.visionx.companion`.
- **Remove the login agent:** `npm run launchagent:uninstall`. This keeps the state folder and the logs.
- **Forget the glasses:** use **Unpair** in **Connection & AI Settings → Pairing**. This deletes the stored pairing code.
- **Remove the Gemini key:** **AI provider → Remove key**.
