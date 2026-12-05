#!/usr/bin/env bash
set -euo pipefail

SIM="${1:-booted}"
GAME_DIR="${2:-$HOME/Downloads/Gothic/Gothic2}"
TARGET_NAME="${3:-Gothic2}"
BUNDLE_ID="dev.gothicport.app"

CONTAINER="$(xcrun simctl get_app_container "$SIM" "$BUNDLE_ID" data)"
DEST="$CONTAINER/Documents/$TARGET_NAME"
mkdir -p "$DEST/_work"
rm -rf "$DEST/Data" "$DEST/_work/Data"
cp -cR "$GAME_DIR/Data" "$DEST/Data"
if [ -d "$GAME_DIR/_work/Data" ]; then
  cp -cR "$GAME_DIR/_work/Data" "$DEST/_work/Data"
fi
SYSTEM_DIR="$(find "$GAME_DIR" -maxdepth 1 -type d -iname system | head -n 1)"
if [ -n "$SYSTEM_DIR" ]; then
  mkdir -p "$DEST/System"
  find "$SYSTEM_DIR" -maxdepth 1 -type f -iname "*.ini" -exec cp -c {} "$DEST/System/" \;
fi
echo "$DEST"
