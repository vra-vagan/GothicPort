#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT/apple"
xcodegen generate --quiet
xcodebuild -project GothicPort.xcodeproj -scheme GothicPort -configuration Debug \
  -destination 'generic/platform=iOS Simulator' -derivedDataPath "$ROOT/build/ios" -quiet build
echo "$ROOT/build/ios/Build/Products/Debug-iphonesimulator/GothicPort.app"
