# Release checklist

Run before every npm publish.

## 1. Versioning

- [ ] Bump `version` in `package.json`, `Docul.podspec`, and
      `android/build.gradle` (`versionName`) together (SemVer).
- [ ] If the C ABI or native view contract changed, treat it as breaking.

## 2. PDFium pin

- [ ] Review `cpp/third_party/pdfium.version` (`PDFIUM_TAG`, base URL,
      per-archive SHA-256). Update all fields together when bumping.
- [ ] Re-run `cpp/scripts/fetch-pdfium.sh --platform all` and the host test
      suite (`ctest`) against the new binaries.
- [ ] Update `THIRD_PARTY_NOTICES.md` if the license or attribution changed.

## 3. Tests

- [ ] `npm test` (jest) and `npm run build` clean.
- [ ] `ctest` green on debug, release, debug-asan, debug-tsan.
- [ ] CI green on the release commit (cpp, typescript, android, ios jobs).

## 4. Package dry-run

- [ ] `npm pack --dry-run` — verify `files` includes `build/`, `ios/`
      (with `pdfium.xcframework` + `pdfium/include`), the whitelisted `android/`
      paths (`build.gradle`, `src/main/{AndroidManifest.xml,java,cpp,jniLibs}`,
      `pdfium/include`), `cpp/src`, `cpp/include`, podspec, expo-module config,
      LICENSE, README, THIRD_PARTY_NOTICES.
- [ ] The tarball contains no `android/build/`, no `android/.cxx/`, and no
      hardlink entries (CI enforces all three).
- [ ] `prepack` (`scripts/prepare-package.sh`) completes: tsc build, iOS +
      Android PDFium fetch, xcframework assembly, Android staging.
- [ ] Install the tarball into a clean Expo project (`example/` or a fresh
      `create-expo-app`) and verify `<PdfView>` opens a local and a remote
      PDF on both platforms.

## 5. Publish

- [ ] `npm publish` (or `npm publish --tag next` for prereleases).
- [ ] Smoke-test `npm install docul-sdk` in a clean consumer project.
- [ ] Tag the release commit.
