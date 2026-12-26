#!/bin/bash
# Stops the VisionX gateway LaunchAgent and removes it and its installed copy.
# Keeps the logs and the
# gateway's state folder (settings; the background credential is removed by
# turning background operation off in the website, or delete
# "~/Library/Application Support/VisionX Companion").
set -euo pipefail

LABEL="${VISIONX_LAUNCHD_LABEL:-com.visionx.companion}"
PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
DOMAIN="gui/$(id -u)"

if launchctl print "$DOMAIN/$LABEL" >/dev/null 2>&1; then
  launchctl bootout "$DOMAIN/$LABEL"
  echo "Stopped $LABEL."
else
  echo "$LABEL was not running."
fi
if [ -f "$PLIST" ]; then
  rm "$PLIST"
  echo "Removed $PLIST."
fi
APP="$HOME/Library/Application Support/VisionX Companion/app"
if [ -d "$APP" ]; then
  rm -rf "$APP"
  echo "Removed the installed copy ($APP)."
fi
