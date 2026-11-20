#!/usr/bin/env bash
# docul — stage the pinned Android PDFium binaries into the module so the
# npm package is self-contained (no cpp/third_party checkout needed).
#
#   android/src/main/jniLibs/<abi>/libpdfium.so   → packaged by AGP
#   android/pdfium/include/                        → CMake header search path
#
# Run cpp/scripts/fetch-pdfium.sh --platform android first.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
TP="${ROOT}/cpp/third_party/pdfium"
JNI_LIBS="${ROOT}/android/src/main/jniLibs"
INCLUDE_OUT="${ROOT}/android/pdfium/include"

# cpp/third_party name → ANDROID_ABI / jniLibs name
PAIRS="android-arm:armeabi-v7a android-arm64:arm64-v8a android-x86:x86 android-x64:x86_64"

rm -rf "${JNI_LIBS}" "${ROOT}/android/pdfium"
mkdir -p "${INCLUDE_OUT}"

count=0
for pair in ${PAIRS}; do
  src="${pair%%:*}"
  abi="${pair##*:}"
  so="${TP}/${src}/lib/libpdfium.so"
  [[ -f "${so}" ]] || {
    echo "stage-android-pdfium: missing ${so} — run cpp/scripts/fetch-pdfium.sh --platform android" >&2
    exit 1
  }
  mkdir -p "${JNI_LIBS}/${abi}"
  # Use a fresh inode for every ABI. `cp` can leave a hardlink to a Gradle
  # build intermediate, which npm's tar writer emits as a link entry pointing
  # outside the package once build output is excluded from the tarball.
  rm -f "${JNI_LIBS}/${abi}/libpdfium.so"
  cat "${so}" > "${JNI_LIBS}/${abi}/libpdfium.so"
  [[ -s "${JNI_LIBS}/${abi}/libpdfium.so" ]] || {
    echo "stage-android-pdfium: failed to stage ${abi}" >&2
    exit 1
  }
  count=$((count + 1))
done

cp -R "${TP}/android-arm64/include/." "${INCLUDE_OUT}/"

echo "stage-android-pdfium: staged ${count} ABIs into android/src/main/jniLibs and android/pdfium/include"
