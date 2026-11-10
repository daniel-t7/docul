# Technical Documentation and Development Plan
## `docul` — High-Performance Mobile PDF Engine

---

## 1. Purpose and Scope of the SDK
- **Mission:** Creating a modern, fast, lightweight, and completely independent open-source/open-core alternative to expensive corporate solutions (such as PSPDFKit).
- **Target Audience:** Mobile app developers (React Native/Expo) who need a powerful PDF reader with native performance without complex and expensive licensing agreements.
- **Key Advantage:** Using a high-performance C++ core (PDFium) for maximum rendering speed and low memory consumption compared to pure WebView solutions.

---

## 2. Scope and Core Features

### MVP (Minimum Viable Product)
- High-performance opening and rendering of local and remote PDF files.
- Smooth gesture-based controls (pinch-to-zoom, fast scrolling/flipping).
- Core UI components: `<PdfView>` (main reader) and `<PdfThumbnail>` (thumbnail bar).

### Future Scope (Enterprise / Paid Modules)
- Annotations (markers, drawing, adding notes).
- Filling interactive forms (AcroForms / XFA).
- Digital signatures and secure documents.

---

## 3. Supported Platforms

| Phase | Platform / Technology | Integration Description |
| :--- | :--- | :--- |
| **Phase 1 (Current)** | React Native (Expo) | Using Expo Modules API for iOS and Android |
| **Phase 2 (Future)** | iOS Native (Swift) | Direct native SDK access via Swift Package Manager |
| **Phase 2 (Future)** | Android Native (Kotlin) | Direct native SDK access via Gradle / Maven |
| **Phase 3 (Future)** | Web (Next.js / React) | Web-based compatibility with PDF.js engine |

---

## 4. Architecture and Structure
The project follows a modular three-tier architecture to ensure core independence and fast communication between layers:

```text
docul/
├── package.json              <-- npm package configuration
├── cpp/                      <-- 1. C++ CORE (PDFium engine + CMake)
├── src/                      <-- 2. REACT NATIVE / TS LAYER (Public components)
└── android/ & ios/           <-- 3. NATIVE WRAPPERS (Expo Modules / Swift & Kotlin)
```

- **Layer 1 (Core C++):** Reads the bytes of the PDF file and extracts raster images/text via PDFium.
- **Layer 2 (Native Bridge):** Transfers data to native UI views (UIKit / Android Views) without delay.
- **Layer 3 (TypeScript/React):** Provides clean, declarative React components to the end developer.

---

## 5. Public API and Usage
Developers integrate the library in an extremely easy and intuitive way within their React Native application:

```tsx
import { PdfView } from 'docul';

export default function App() {
  return (
    <PdfView 
      source={{ uri: 'https://example.com/document.pdf' }}
      style={{ flex: 1 }}
      maxZoom={5.0}
      onLoadComplete={(numberOfPages) => console.log(`Loaded ${numberOfPages} pages`)}
      onPageChange={(currentPage) => console.log(`Current: ${currentPage}`)}
    />
  );
}
```

---

## 6. Installation and Configuration

### Installation
Mounting the package in the project via npm:

```bash
npm install docul
```

### Configuration
Thanks to Expo Modules API, native links to iOS (CocoaPods) and Android (Gradle/CMake) happen completely automatically when running the native application build command:

```bash
# For iOS build
npx expo run:ios

# For Android build
npx expo run:android
```

---

## 7. Authentication, Security, and Error Handling
- **File Security:** Support for encrypted/password-protected PDF documents by passing a password parameter in the component's properties.
- **Error Handling:** In case of file parsing errors (corrupted PDF, invalid link), the C++ core returns an appropriate error code, which is caught in the JavaScript layer as a standard `Error` event (`onError`), preventing a crash of the entire application.
- **Network Security:** Use of secure HTTPS protocols when downloading remote documents with the ability to integrate Custom Auth Headers (e.g., `Authorization: Bearer token`).

---

## 8. Networking and Data Management

### Memory Management and Caching
- Remote PDF files are downloaded to the device's local cache (Temporary directory) to avoid re-downloading on subsequent openings.
- The C++ core manages pages dynamically (Lazy Loading), loading into memory only currently visible pages and freeing up those that the user has scrolled past.

---

## 9. Testing and Quality Assurance
- **Unit Tests:** Testing TypeScript interfaces and business logic with Jest.
- **Integration Tests:** Testing native modules on iOS and Android simulators.
- **Performance Benchmark:** Monitoring RAM and FPS usage during intensive scrolling of heavy technical drawings or textbooks.

---

## 10. Versioning
- Using **Semantic Versioning (SemVer)** — `MAJOR.MINOR.PATCH` (e.g., `1.0.0`).
- Any change in the C++ core that breaks compatibility leads to an increase in the Major version.

---

## 11. Release and Distribution
- **npm Registry:** Publishing the package as open source via the `npm publish` command.
- **Binary Distribution:** Distribution of compiled C++ binaries (`.xcframework` for iOS and `.aar` for Android) directly via the npm package so the user doesn't have to compile them manually.

---

## 12. Support and Future Development (Roadmap)

### Business Model (Open-Core)
- **Community Edition (Free):** Basic PDF viewer, scroll, zoom, thumbnails.
- **Enterprise Edition (Paid):** Advanced annotations, digital signatures, and priority technical support.

### Support
Opening GitHub Issues for bug reports, community pull requests, and regular monthly dependency updates (including updating PDFium to the latest Google Chrome versions for security).