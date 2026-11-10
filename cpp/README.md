# docul C++ core

Configure and build with the repository presets:

```sh
cd cpp
./scripts/fetch-pdfium.sh --platform host
cmake --preset debug
cmake --build build/debug
ctest --test-dir build/debug --output-on-failure
```

The fetch script reads the pinned version and SHA-256 manifest from
`cpp/third_party/pdfium.version`, verifies the archive, and installs it under
`cpp/third_party/pdfium/`. Use `--platform android` or `--platform ios` for
cross-platform distributions.

`docul/docul.h` and `docul/docul_types.h` are the stable C boundary. They
contain only C-compatible declarations and opaque handles; callers own every
returned document, bitmap, and pixel view. Pointer-returning functions report
detailed failures through `docul_last_error()`. Double destruction and
use-after-close are reported as `DOCUL_INVALID_HANDLE`; pixel views remain valid
after their bitmap handle is
destroyed.

The C ABI is synchronous. PDFium calls are serialized internally, while
pixel views may be read without holding the PDFium lock. Configure the
per-engine cache before opening documents with `docul_cache_configure()`.

The exported C symbols are marked with `DOCUL_API` so the same header can be
used by shared-library wrappers on Windows, macOS, Android, and iOS.

Advanced core APIs in `docul/advanced.hpp` provide UTF-8 text extraction,
substring search, link enumeration, and callback-cancellable progressive
rendering. The equivalent C functions use caller-owned output buffers and
return the required size when a buffer is too small.
