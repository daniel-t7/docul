#!/usr/bin/env bash
# docul — prepare the npm package: build TypeScript, fetch the pinned PDFium
# binaries for both platforms, assemble the iOS xcframework, and stage the
# Android native libraries. Runs automatically via the package.json "prepack"
# script on `npm pack` / `npm publish`.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${ROOT}"

echo "==> TypeScript build"
rm -rf "${ROOT}/build"
npm run build

echo "==> Fetch PDFium (ios + android)"
bash cpp/scripts/fetch-pdfium.sh --platform ios
bash cpp/scripts/fetch-pdfium.sh --platform android

echo "==> iOS xcframework"
bash cpp/scripts/make-ios-xcframework.sh

echo "==> Android staging"
bash scripts/stage-android-pdfium.sh

echo "prepare-package: done"
