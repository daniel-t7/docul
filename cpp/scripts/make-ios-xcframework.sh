#!/usr/bin/env bash
# docul — assemble ios/pdfium.xcframework from the pinned pdfium-binaries
# archives fetched by scripts/fetch-pdfium.sh --platform ios.
#
# xcodebuild -create-xcframework is unavailable without a full Xcode install,
# so this script performs the equivalent assembly manually: it copies the
# device framework, lipo-merges the two simulator slices into one fat
# simulator framework, and writes the xcframework Info.plist.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CPP_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
REPO_ROOT="$(cd "${CPP_ROOT}/.." && pwd)"
TP="${CPP_ROOT}/third_party/pdfium"
OUT="${REPO_ROOT}/ios/pdfium.xcframework"

for d in ios-device-arm64 ios-simulator-arm64 ios-simulator-x64; do
  [[ -f "${TP}/${d}/lib/pdfium.framework/pdfium" ]] \
    || { echo "make-ios-xcframework: missing ${TP}/${d} — run scripts/fetch-pdfium.sh --platform ios first" >&2; exit 1; }
done

rm -rf "${OUT}"
mkdir -p "${OUT}/ios-arm64" "${OUT}/ios-arm64_x86_64-simulator"
cp -R "${TP}/ios-device-arm64/lib/pdfium.framework" "${OUT}/ios-arm64/"

SIM_TMP="$(mktemp -d)"
trap 'rm -rf "${SIM_TMP}"' EXIT
cp -R "${TP}/ios-simulator-arm64/lib/pdfium.framework" "${SIM_TMP}/pdfium.framework"
lipo -create \
  "${TP}/ios-simulator-arm64/lib/pdfium.framework/pdfium" \
  "${TP}/ios-simulator-x64/lib/pdfium.framework/pdfium" \
  -output "${SIM_TMP}/pdfium.framework/pdfium"
cp -R "${SIM_TMP}/pdfium.framework" "${OUT}/ios-arm64_x86_64-simulator/"

cat > "${OUT}/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>AvailableLibraries</key>
	<array>
		<dict>
			<key>BinaryPath</key>
			<string>pdfium.framework/pdfium</string>
			<key>LibraryIdentifier</key>
			<string>ios-arm64</string>
			<key>LibraryPath</key>
			<string>pdfium.framework</string>
			<key>SupportedArchitectures</key>
			<array>
				<string>arm64</string>
			</array>
			<key>SupportedPlatform</key>
			<string>ios</string>
		</dict>
		<dict>
			<key>BinaryPath</key>
			<string>pdfium.framework/pdfium</string>
			<key>LibraryIdentifier</key>
			<string>ios-arm64_x86_64-simulator</string>
			<key>LibraryPath</key>
			<string>pdfium.framework</string>
			<key>SupportedArchitectures</key>
			<array>
				<string>arm64</string>
				<string>x86_64</string>
			</array>
			<key>SupportedPlatform</key>
			<string>ios</string>
			<key>SupportedPlatformVariant</key>
			<string>simulator</string>
		</dict>
	</array>
	<key>CFBundlePackageType</key>
	<string>XFWK</string>
	<key>XCFrameworkFormatVersion</key>
	<string>1.0</string>
</dict>
</plist>
PLIST

# Also stage the public PDFium headers next to the xcframework so the
# podspec does not depend on the gitignored third_party tree.
PDFIUM_INCLUDE="${REPO_ROOT}/ios/pdfium/include"
rm -rf "${REPO_ROOT}/ios/pdfium"
mkdir -p "${PDFIUM_INCLUDE}"
cp -R "${TP}/ios-device-arm64/include/." "${PDFIUM_INCLUDE}/"

echo "make-ios-xcframework: wrote ${OUT} and ${PDFIUM_INCLUDE}"
