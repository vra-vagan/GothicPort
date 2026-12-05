#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CONFIG="${GP_CONFIG:-Debug}"
cd "$ROOT/apple"
xcodegen generate --quiet
xcodebuild -project GothicPort.xcodeproj -scheme GothicPortMac -configuration "$CONFIG" \
  -destination 'platform=macOS,variant=Mac Catalyst' -derivedDataPath "$ROOT/build/mac" \
  CODE_SIGN_IDENTITY=- CODE_SIGN_STYLE=Manual DEVELOPMENT_TEAM= -quiet build
echo "$ROOT/build/mac/Build/Products/$CONFIG-maccatalyst/GothicPort.app"
