# docul

High-performance PDF rendering for React Native and Expo, backed by a C++
core built on PDFium (chromium/8152).

- Lazy multi-page rendering with viewport prefetch and bitmap recycling
- Pinch zoom with resolution-aware re-rendering
- Local files, `file://`, `content://`, inline base64, and HTTPS sources
  with custom headers, download caching, and cancellation
- Text extraction, search, and link enumeration through the C ABI
- iOS 17+ and Android (arm64-v8a, armeabi-v7a, x86, x86_64)

## Installation

```sh
npm install docul
npx expo prebuild
```

The published package is self-contained: the npm `prepack` step fetches the
pinned PDFium binaries, assembles `ios/pdfium.xcframework`, and stages the
Android `.so` files. No manual native setup is required.

For local development from this repository, see
`scripts/prepare-package.sh`.

## Usage

```tsx
import { PdfView, PdfThumbnail } from 'docul';

<PdfView
  source={{
    uri: 'https://example.com/report.pdf',
    headers: { Authorization: 'Bearer …' }, // optional
    password: '…',                          // optional, for encrypted PDFs
  }}
  maxZoom={5}
  onLoadComplete={(e) => console.log(e.nativeEvent.numberOfPages)}
  onPageChange={(e) => console.log(e.nativeEvent.page)}   // zero-based
  onError={(e) => console.log(e.nativeEvent.code, e.nativeEvent.message)}
/>

<PdfThumbnail source={source} page={0} style={{ width: 120, height: 160 }} />
```

### Source formats

`source` is either a string URI or an object:

| Field      | Type                    | Notes                                        |
|------------|-------------------------|----------------------------------------------|
| `uri`      | `string`                | Local path, `file://`, `content://`, `https://` |
| `data`     | `string`                | Base64-encoded PDF bytes                     |
| `headers`  | `Record<string,string>` | HTTPS requests only                          |
| `password` | `string`                | Passed to the core for encrypted documents   |

Remote sources must use `https://`. Downloads are cached in the platform
cache directory (keyed by URL + headers, ~100 MB LRU-style eviction), so
offline reuse works after the first successful fetch. Replacing `source`
cancels in-flight downloads and renders.

### Events and error codes

`onError` delivers `{ code, message }`. Core codes pass through unchanged:

- `2` file, `3` format, `4` password, `5` security, `6` page
- `101` invalid handle, `102` invalid argument, `104` page out of range,
  `105` render aborted

Bridge-level networking codes:

- `200` network error, `201` cancelled, `202` invalid response,
  `203` cache error

## Platform requirements

- iOS 17.0+, Xcode 16+, CocoaPods
- Android API 24+ (Expo defaults), NDK with C++20
- React Native 0.8x / Expo SDK 5x (new architecture supported)

## Known limitations

- Rendering only — no annotation editing, AcroForm/XFA, signatures, or
  text selection UI (see `docs/implementation-plan-mvp-completion.md`,
  "Deferred after MVP").
- Remote sources are download-then-render; there is no HTTP range streaming.
- `http://` (cleartext) is not supported.

## Development

```sh
npm install
npm run build   # tsc → build/
npm test        # jest
```

C++ core (host tests, benchmarks):

```sh
cd cpp
./scripts/fetch-pdfium.sh --platform host
cmake --preset debug && cmake --build --preset debug
ctest --test-dir build/debug --output-on-failure
```

See `docs/implementation-plan-mvp-completion.md` for the phase plan and
`cpp/docs/benchmarks.md` for host benchmark numbers.
