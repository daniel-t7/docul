#!/usr/bin/env bash
# docul — fetch the pinned prebuilt PDFium binaries (bblanchon/pdfium-binaries).
#
# Reads pins + SHA-256 checksums from third_party/pdfium.version, downloads,
# verifies and extracts the archives into third_party/pdfium/<install-dir>/.
#
# Usage:
#   ./fetch-pdfium.sh --platform <target> [--force]
#     <target>: host                                        → macOS archive for this machine
#              mac-arm64 | mac-x64                          → explicit macOS archive
#              android                                      → all 4 android ABIs
#              android-arm | android-arm64 | android-x64 | android-x86
#              ios                                          → device + both simulators
#              ios-device-arm64 | ios-simulator-arm64 | ios-simulator-x64
#              all                                         → everything in the manifest
#   ./fetch-pdfium.sh --list                                → show the manifest
#
# Idempotent: a platform whose stamp file already matches PDFIUM_TAG is
# skipped, unless --force is given. Requires only curl, tar and a sha256 tool.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CPP_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
VERSION_FILE="${CPP_ROOT}/third_party/pdfium.version"
DEST_ROOT="${CPP_ROOT}/third_party/pdfium"
STAMP_NAME=".docul-pdfium-stamp"

die() { printf 'fetch-pdfium: error: %s\n' "$*" >&2; exit 1; }
info() { printf 'fetch-pdfium: %s\n' "$*"; }

# --- manifest ---------------------------------------------------------------
PDFIUM_TAG=""
PDFIUM_VERSION=""
PDFIUM_BASE_URL=""
MANIFEST_DIRS=()
MANIFEST_ARCHIVES=()
MANIFEST_SHAS=()

[[ -f "${VERSION_FILE}" ]] || die "manifest not found: ${VERSION_FILE}"
while IFS= read -r line; do
  case "${line}" in
    ''|'#'*) continue ;;
    PDFIUM_TAG=*)        PDFIUM_TAG="${line#PDFIUM_TAG=}" ;;
    PDFIUM_VERSION=*)    PDFIUM_VERSION="${line#PDFIUM_VERSION=}" ;;
    PDFIUM_BASE_URL=*)   PDFIUM_BASE_URL="${line#PDFIUM_BASE_URL=}" ;;
    *)
      read -r dir archive sha <<< "${line}"
      [[ -n "${dir}" && -n "${archive}" && -n "${sha}" ]] || die "bad manifest line: ${line}"
      MANIFEST_DIRS+=("${dir}")
      MANIFEST_ARCHIVES+=("${archive}")
      MANIFEST_SHAS+=("${sha}")
      ;;
  esac
done < "${VERSION_FILE}"

[[ -n "${PDFIUM_TAG}" && -n "${PDFIUM_BASE_URL}" ]] || die "manifest is missing PDFIUM_TAG/PDFIUM_BASE_URL"
[[ ${#MANIFEST_DIRS[@]} -gt 0 ]] || die "manifest contains no archives"

sha256_of() {
  if command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "$1" | cut -d' ' -f1
  else
    sha256sum "$1" | cut -d' ' -f1
  fi
}

# manifest_index_of <dir> → prints index of <dir> in the manifest
manifest_index_of() {
  local i
  for i in "${!MANIFEST_DIRS[@]}"; do
    if [[ "${MANIFEST_DIRS[$i]}" == "$1" ]]; then
      echo "${i}"
      return 0
    fi
  done
  return 1
}

resolve_platform() {
  case "$1" in
    host)
      local sys mach
      sys="$(uname -s)"
      mach="$(uname -m)"
      case "${sys}:${mach}" in
        Darwin:arm64)  echo "mac-arm64" ;;
        Darwin:x86_64) echo "mac-x64" ;;
        *) die "unsupported host: ${sys} ${mach} — pass an explicit platform" ;;
      esac
      ;;
    android) echo "android-arm android-arm64 android-x64 android-x86" ;;
    ios)     echo "ios-device-arm64 ios-simulator-arm64 ios-simulator-x64" ;;
    all)     echo "${MANIFEST_DIRS[*]}" ;;
    *)       echo "$1" ;;
  esac
}

fetch_one() {
  local idx dir archive sha dest url tmp actual
  idx="$1"; dir="${MANIFEST_DIRS[$idx]}"; archive="${MANIFEST_ARCHIVES[$idx]}"
  sha="${MANIFEST_SHAS[$idx]}"
  dest="${DEST_ROOT}/${dir}"
  url="${PDFIUM_BASE_URL}/${PDFIUM_TAG}/${archive}"

  if [[ -f "${dest}/${STAMP_NAME}" && "$(cat "${dest}/${STAMP_NAME}")" == "${PDFIUM_TAG}" && "${FORCE}" == "no" ]]; then
    info "skip ${dir} (${PDFIUM_TAG} already installed)"
    return 0
  fi

  info "fetch ${archive} → ${dir}"
  tmp="$(mktemp -d)"
  trap 'rm -rf "${tmp}"' RETURN

  curl -fsSL --retry 3 -o "${tmp}/${archive}" "${url}" \
    || die "download failed: ${url}"

  actual="$(sha256_of "${tmp}/${archive}")"
  [[ "${actual}" == "${sha}" ]] \
    || die "checksum mismatch for ${archive}: expected ${sha}, got ${actual}"

  mkdir "${tmp}/extract"
  tar -xzf "${tmp}/${archive}" -C "${tmp}/extract"

  # Sanity: the archive must contain the CMake package config and a library.
  [[ -f "${tmp}/extract/PDFiumConfig.cmake" ]] || die "${archive}: PDFiumConfig.cmake missing"
  ls "${tmp}/extract/lib"/libpdfium.* >/dev/null 2>&1 \
    || ls "${tmp}/extract/lib"/pdfium.framework >/dev/null 2>&1 \
    || die "${archive}: no pdfium library found in lib/"

  printf '%s' "${PDFIUM_TAG}" > "${tmp}/extract/${STAMP_NAME}"
  rm -rf "${dest}"
  mv "${tmp}/extract" "${dest}"
  info "installed ${dir} (PDFium ${PDFIUM_VERSION}, ${PDFIUM_TAG})"
}

FORCE="no"
PLATFORM=""
COMMAND="fetch"
while [[ $# -gt 0 ]]; do
  case "$1" in
    --platform) [[ $# -ge 2 ]] || die "--platform requires a value"; PLATFORM="$2"; shift 2 ;;
    --force)    FORCE="yes"; shift ;;
    --list)     COMMAND="list"; shift ;;
    -h|--help)  sed -n '2,20p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *)          die "unknown argument: $1" ;;
  esac
done

if [[ "${COMMAND}" == "list" ]]; then
  printf 'PDFium %s (%s)\n' "${PDFIUM_VERSION}" "${PDFIUM_TAG}"
  local_i=0
  for local_i in "${!MANIFEST_DIRS[@]}"; do
    printf '  %-20s %-32s %s\n' \
      "${MANIFEST_DIRS[$local_i]}" "${MANIFEST_ARCHIVES[$local_i]}" "${MANIFEST_SHAS[$local_i]}"
  done
  exit 0
fi

[[ -n "${PLATFORM}" ]] || die "missing --platform (try --platform host)"

mkdir -p "${DEST_ROOT}"
FAILED="no"
while read -r target; do
  [[ -n "${target}" ]] || continue
  idx="$(manifest_index_of "${target}")" \
    || die "unknown platform '${target}' — see --list"
  fetch_one "${idx}" || FAILED="yes"
done < <(resolve_platform "${PLATFORM}" | tr ' ' '\n')

[[ "${FAILED}" == "no" ]] || exit 1
info "done."
