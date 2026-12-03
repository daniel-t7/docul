# docul

![React Native](https://badgen.net/badge/React%20Native/0.88/black?icon=react)
![Expo](https://badgen.net/badge/Expo/58/black?icon=expo)
![TypeScript](https://badgen.net/badge/TypeScript/6/black?icon=typescript)
![C++](https://badgen.net/badge/C%2B%2B/20/black?icon=cplusplus)
![PDFium](https://badgen.net/badge/PDFium/chromium%2F8152/black)

High-performance PDF rendering for React Native and Expo, backed by a C++
core built on PDFium (chromium/8152).

- Lazy multi-page rendering with viewport prefetch and bitmap recycling
- Pinch zoom with resolution-aware re-rendering
- Freehand pen, highlighter and eraser overlay with undo
- Local files, `file://`, `content://`, inline base64, and HTTPS sources
  with custom headers, download caching, and cancellation
- Text extraction, search, and link enumeration through the C ABI
- iOS 16.4+ and Android (arm64-v8a, armeabi-v7a, x86, x86_64)

## Installation

```sh
npm install docul-sdk
npx expo prebuild
```

The published package is self-contained: the npm `prepack` step fetches the
pinned PDFium binaries, assembles `ios/pdfium.xcframework`, and stages the
Android `.so` files. No manual native setup is required.

The library contains custom native code, so Expo Go is not supported — use a
development build (`npx expo run:android` / `npx expo run:ios`).

For local development from this repository, see `scripts/prepare-package.sh`.

## Usage

```tsx
import { PdfView, PdfThumbnail } from 'docul-sdk';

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

### Drawing

| Prop           | Type                                        | Default  | Notes                          |
|----------------|---------------------------------------------|----------|--------------------------------|
| `drawingTool`  | `'none' \| 'pen' \| 'highlighter' \| 'eraser'` | `'none'` | Set to a tool to enable drawing |
| `drawingColor` | `string`                                    | black    | Any CSS color string           |
| `drawingWidth` | `number`                                    | `4`      | Stroke width in points         |
| `undoCount`    | `number`                                    | `0`      | Increment to undo the last stroke |
| `onStroke`     | `(e) => void`                               | —        | Fires when a stroke ends       |

```tsx
<PdfView
  source={source}
  drawingTool="highlighter"
  drawingColor="#ffe066"
  drawingWidth={12}
  undoCount={undoCount}
  onStroke={(e) => console.log(e.nativeEvent.page, e.nativeEvent.strokeCount)}
/>
```

Strokes are rendered as a view-layer overlay over the PDF pages. They are not
flattened into the document bytes and are not persisted across reloads.

### Events and error codes

`onError` delivers `{ code, message }`. Core codes pass through unchanged:

- `2` file, `3` format, `4` password, `5` security, `6` page
- `101` invalid handle, `102` invalid argument, `104` page out of range,
  `105` render aborted

Bridge-level networking codes:

- `200` network error, `201` cancelled, `202` invalid response,
  `203` cache error

`onStroke` delivers `{ page, strokeCount }` (page is zero-based).

## Platform requirements

- Node.js 22.13+ (Expo SDK 58 tooling)
- iOS 16.4+, Xcode 26.4+, CocoaPods (Expo SDK 58 targets iOS 27 and requires Swift 6.2)
- Android API 24+ (Expo defaults), NDK with C++20
- React Native 0.8x / Expo SDK 5x (new architecture supported)

## Known limitations

- Freehand strokes are an overlay only — no annotation serialization into the
  PDF, and no AcroForm/XFA, signature, or text-selection UI.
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

See `cpp/docs/benchmarks.md` for host benchmark numbers.
