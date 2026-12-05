#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TEAM="${GP_TEAM:-$(cat "$ROOT/scripts/.team" 2>/dev/null || true)}"
if [ -z "$TEAM" ]; then
  echo "set GP_TEAM to your Apple development team id (or put it into scripts/.team)" >&2
  exit 1
fi
BUNDLE_ID="dev.gothicport.app"
PROFILES="$HOME/Library/Developer/Xcode/UserData/Provisioning Profiles"

DEVICE="${1:-}"
if [ -z "$DEVICE" ]; then
  DEVICE="$(xcrun devicectl list devices 2>/dev/null | awk '/iPhone/ && /connected|available/ {for (i = 1; i <= NF; i++) if ($i ~ /^[0-9A-F]{8}-[0-9A-F]{16}$/ || $i ~ /^[0-9A-F]{8}-[0-9A-F]{4}-/) {print $i; exit}}')"
fi
if [ -z "$DEVICE" ]; then
  DEVICE="$(xcrun xctrace list devices 2>/dev/null | awk -F'[()]' '/iPhone/ && !/Simulator/ {print $(NF-1); exit}')"
fi
if [ -z "$DEVICE" ]; then
  echo "no iPhone found: connect it by cable or pass its id" >&2
  exit 1
fi

now="$(date -u +%s)"
if [ -d "$PROFILES" ]; then
  for file in "$PROFILES"/*.mobileprovision; do
    [ -e "$file" ] || continue
    plist="$(security cms -D -i "$file" 2>/dev/null)" || continue
    echo "$plist" | grep -q "$BUNDLE_ID" || continue
    expiry="$(echo "$plist" | plutil -extract ExpirationDate raw -o - - 2>/dev/null || true)"
    [ -n "$expiry" ] || continue
    expiry_s="$(date -u -j -f "%Y-%m-%dT%H:%M:%SZ" "$expiry" +%s 2>/dev/null || echo 0)"
    if [ "$expiry_s" -le "$((now + 86400))" ]; then
      echo "removing old profile $(basename "$file") ($expiry)"
      rm -f "$file"
    fi
  done
fi

(cd "$ROOT/apple" && xcodegen generate --quiet)
xcodebuild -project "$ROOT/apple/GothicPort.xcodeproj" -scheme GothicPort -configuration Release \
  -destination "id=$DEVICE" -derivedDataPath "$ROOT/build/device" -allowProvisioningUpdates \
  DEVELOPMENT_TEAM="$TEAM" build -quiet

APP="$ROOT/build/device/Build/Products/Release-iphoneos/GothicPort.app"
xcrun devicectl device install app --device "$DEVICE" "$APP"
echo "signed until: $(security cms -D -i "$APP/embedded.mobileprovision" | plutil -extract ExpirationDate raw -o - -)"
