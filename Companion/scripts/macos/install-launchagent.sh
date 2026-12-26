#!/bin/bash
# Installs the VisionX gateway as a macOS LaunchAgent: it starts at login,
# restarts if it crashes, and keeps working with the browser closed or the
# display off. It does not keep the Mac awake: while the Mac sleeps or is off,
# nothing is processed.
#
#   scripts/macos/install-launchagent.sh      install (or reinstall) and start
#   scripts/macos/uninstall-launchagent.sh    stop and remove
#
# macOS does not let background agents read ~/Documents (a privacy-protected
# folder), so the built gateway is copied to
#   ~/Library/Application Support/VisionX Companion/app
# with its production dependencies, the .env file and certs/ (if present).
# Run this script again after `npm run build` or after editing .env.
#
# Logs: ~/Library/Logs/VisionX Companion/gateway.log
set -euo pipefail

LABEL="${VISIONX_LAUNCHD_LABEL:-com.visionx.companion}"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
NODE="${NODE_BIN:-$(command -v node || true)}"
[ -n "$NODE" ] || NODE="$HOME/.local/node/bin/node"
if [ ! -x "$NODE" ]; then
  echo "Node.js not found. Install it, or set NODE_BIN=/path/to/node." >&2
  exit 1
fi
NODE="$(cd "$(dirname "$NODE")" && pwd)/$(basename "$NODE")"
if [ ! -f "$ROOT/dist/index.html" ]; then
  echo "The website is not built yet: run 'npm run build' in $ROOT first." >&2
  exit 1
fi

NPM="$(dirname "$NODE")/npm"
[ -x "$NPM" ] || NPM="$(command -v npm || true)"
if [ -z "$NPM" ]; then
  echo "npm not found next to $NODE." >&2
  exit 1
fi

APP="$HOME/Library/Application Support/VisionX Companion/app"
echo "Copying the gateway to $APP ..."
mkdir -p "$APP"
chmod 700 "$HOME/Library/Application Support/VisionX Companion"
rsync -a --delete --exclude node_modules --exclude .env --exclude certs \
  "$ROOT/server" "$ROOT/dist" "$ROOT/package.json" "$ROOT/package-lock.json" "$APP/"
rm -rf "$APP/certs"
if [ -f "$ROOT/.env" ]; then
  install -m 600 "$ROOT/.env" "$APP/.env"
else
  rm -f "$APP/.env"
fi
if [ -d "$ROOT/certs" ]; then
  mkdir -p "$APP/certs" && chmod 700 "$APP/certs"
  cp -p "$ROOT"/certs/* "$APP/certs/"
fi
(cd "$APP" && PATH="$(dirname "$NODE"):$PATH" "$NPM" ci --omit=dev --prefer-offline --no-audit --no-fund --loglevel=error >/dev/null)

LOG_DIR="$HOME/Library/Logs/VisionX Companion"
AGENTS="$HOME/Library/LaunchAgents"
PLIST="$AGENTS/$LABEL.plist"
mkdir -p "$LOG_DIR" "$AGENTS"

xml() { sed -e 's/&/\&amp;/g' -e 's/</\&lt;/g' -e 's/>/\&gt;/g'; }
X_NODE="$(printf '%s' "$NODE" | xml)"
X_ROOT="$(printf '%s' "$APP" | xml)"
X_LOG="$(printf '%s' "$LOG_DIR/gateway.log" | xml)"
X_PATH="$(printf '%s' "$(dirname "$NODE"):/usr/bin:/bin:/usr/sbin:/sbin" | xml)"

cat > "$PLIST" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key><string>$LABEL</string>
  <key>ProgramArguments</key>
  <array>
    <string>$X_NODE</string>
    <string>$X_ROOT/server/index.js</string>
  </array>
  <key>WorkingDirectory</key><string>$X_ROOT</string>
  <key>EnvironmentVariables</key>
  <dict>
    <key>PATH</key><string>$X_PATH</string>
    <key>VISIONX_LAUNCHD</key><string>1</string>
  </dict>
  <key>RunAtLoad</key><true/>
  <!-- Restart after a crash; a clean exit (e.g. another gateway already running) is final. -->
  <key>KeepAlive</key><dict><key>SuccessfulExit</key><false/></dict>
  <key>ThrottleInterval</key><integer>30</integer>
  <key>StandardOutPath</key><string>$X_LOG</string>
  <key>StandardErrorPath</key><string>$X_LOG</string>
</dict>
</plist>
PLIST
plutil -lint "$PLIST" >/dev/null

DOMAIN="gui/$(id -u)"
launchctl bootout "$DOMAIN/$LABEL" 2>/dev/null || true
launchctl bootstrap "$DOMAIN" "$PLIST"
launchctl enable "$DOMAIN/$LABEL"

for _ in 1 2 3 4 5 6 7 8 9 10; do
  if launchctl print "$DOMAIN/$LABEL" 2>/dev/null | grep -q "state = running"; then
    echo "VisionX gateway installed and running ($LABEL)."
    echo "  Website: http://localhost:${PORT:-8000}/  (port from .env if set there)"
    echo "  Log:     $LOG_DIR/gateway.log"
    echo "  Remove:  scripts/macos/uninstall-launchagent.sh"
    exit 0
  fi
  sleep 1
done
echo "Installed, but the gateway is not running. See $LOG_DIR/gateway.log" >&2
echo "(A gateway started from a terminal holds the lock: stop it, then run this again.)" >&2
exit 1
