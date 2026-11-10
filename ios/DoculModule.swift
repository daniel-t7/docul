import ExpoModulesCore
import UIKit
import DoculCore

private struct DoculSource: Record {
  @Field var uri: String = ""
  @Field var headers: [String: String]? = nil
  @Field var password: String? = nil
  @Field var data: String? = nil
}

public final class DoculModule: Module {
  public func definition() -> ModuleDefinition {
    Name("Docul")
    OnDestroy {
      DoculEngine.shared.destroy()
    }
    View(DoculPdfView.self) {
      Prop("source") { (view: DoculPdfView, source: DoculSource) in
        view.open(source: source)
      }
      Prop("maxZoom") { (view: DoculPdfView, value: Double?) in
        view.maxZoom = CGFloat(value ?? 5)
      }
      Events("onLoadComplete", "onPageChange", "onError")
    }
  }
}

// Process-wide docul engine. The C ABI engine owns the PDFium library
// lifecycle and the per-engine caches; it is created lazily and destroyed
// when the Expo module is torn down.
final class DoculEngine {
  static let shared = DoculEngine()
  private let lock = NSLock()
  private var engine: OpaquePointer?
  private var activeViews = 0
  private var activeOperations = 0
  private var shutdownRequested = false

  var handle: OpaquePointer? {
    lock.lock()
    defer { lock.unlock() }
    shutdownRequested = false
    if engine == nil {
      engine = docul_engine_create()
    }
    return engine
  }

  func acquireView() {
    _ = handle
    lock.lock()
    activeViews += 1
    lock.unlock()
  }

  func releaseView() {
    lock.lock()
    activeViews = max(activeViews - 1, 0)
    destroyIfIdle()
    lock.unlock()
  }

  func acquireOperation() {
    lock.lock()
    activeOperations += 1
    lock.unlock()
  }

  func releaseOperation() {
    lock.lock()
    activeOperations = max(activeOperations - 1, 0)
    destroyIfIdle()
    lock.unlock()
  }

  func destroy() {
    lock.lock()
    defer { lock.unlock() }
    shutdownRequested = true
    destroyIfIdle()
  }

  private func destroyIfIdle() {
    guard shutdownRequested, activeViews == 0, activeOperations == 0,
          let engine else { return }
    docul_engine_destroy(engine)
    self.engine = nil
    shutdownRequested = false
  }
}

private func doculError() -> (code: Int32, message: String) {
  let result = docul_last_error()
  let message = withUnsafeBytes(of: result.message) { raw -> String in
    let bytes = raw.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }
    return String(decoding: bytes, as: UTF8.self)
  }
  return (result.code, message)
}

public final class DoculPdfView: ExpoView {
  private let scrollView = UIScrollView()
  private let pagesStack = UIStackView()
  private let queue = DispatchQueue(label: "docul.render", qos: .userInitiated)
  private var generation = 0
  private var document: OpaquePointer?
  private var pageCount = 0
  private var pageSizes: [CGSize] = []

  var maxZoom: CGFloat = 5
  var onLoadComplete = EventDispatcher()
  var onPageChange = EventDispatcher()
  var onError = EventDispatcher()

  required init(appContext: AppContext? = nil) {
    super.init(appContext: appContext)
    DoculEngine.shared.acquireView()
    pagesStack.axis = .vertical
    pagesStack.alignment = .fill
    pagesStack.spacing = 8
    scrollView.addSubview(pagesStack)
    addSubview(scrollView)
  }

  override public func layoutSubviews() {
    super.layoutSubviews()
    scrollView.frame = bounds
    let width = max(bounds.width, 1)
    pagesStack.frame = CGRect(x: 0, y: 0, width: width, height: .greatestFiniteMagnitude)
    pagesStack.layoutIfNeeded()
    scrollView.contentSize = CGSize(width: width, height: pagesStack.frame.height)
  }

  func open(source: DoculSource) {
    closeDocument()
    generation += 1
    let ticket = generation
    pagesStack.arrangedSubviews.forEach { $0.removeFromSuperview() }

    guard let engine = DoculEngine.shared.handle else {
      onError(["code": 100, "message": "docul engine is not initialized"])
      return
    }

    queue.async { [weak self] in
      guard let self else { return }
      DoculEngine.shared.acquireOperation()
      defer { DoculEngine.shared.releaseOperation() }
      self.openAndRender(engine: engine, source: source, ticket: ticket)
    }
  }

  private func openAndRender(engine: OpaquePointer, source: DoculSource, ticket: Int) {
    var document: OpaquePointer?
    if let data = source.data, let bytes = Data(base64Encoded: data) {
      bytes.withUnsafeBytes { raw in
        document = docul_open_memory(
          engine,
          raw.baseAddress,
          raw.count,
          source.password
        )
      }
    } else if !source.uri.isEmpty {
      document = openURI(source.uri, password: source.password, engine: engine)
    }

    guard let document else {
      let error = doculError()
      DispatchQueue.main.async { [weak self] in
        guard let self, self.generation == ticket else { return }
        self.onError(["code": error.code, "message": error.message])
      }
      return
    }

    var count: Int32 = 0
    guard docul_get_page_count(document, &count).code == DOCUL_OK, count > 0 else {
      let error = doculError()
      docul_document_close(document)
      DispatchQueue.main.async { [weak self] in
        guard let self, self.generation == ticket else { return }
        self.onError(["code": error.code, "message": error.message])
      }
      return
    }

    var sizes = [CGSize](repeating: .zero, count: Int(count))
    for index in 0..<Int(count) {
      var width: Float = 0
      var height: Float = 0
      if docul_get_page_size(document, Int32(index), &width, &height).code == DOCUL_OK {
        sizes[index] = CGSize(width: CGFloat(width), height: CGFloat(height))
      }
    }

    // Render every page at the current view width (Phase 7 bridge validation;
    // lazy/recycled rendering lands in Phase 8).
    let targetWidth = max(bounds.width, 1)
    var images: [UIImage?] = []
    for index in 0..<Int(count) {
      if self.generation != ticket { break }
      let size = sizes[index]
      guard size.width > 0, size.height > 0 else { continue }
      let scale = targetWidth / size.width
      let targetHeight = max(Int((size.height * scale).rounded()), 1)
      if let image = renderPage(document: document, index: index,
                                width: Int(targetWidth), height: targetHeight) {
        images.append(image)
      }
    }

    DispatchQueue.main.async { [weak self] in
      guard let self, self.generation == ticket else {
        docul_document_close(document)
        return
      }
      self.document = document
      self.pageCount = Int(count)
      self.pageSizes = sizes
      for image in images {
        guard let image else { continue }
        let imageView = UIImageView(image: image)
        imageView.contentMode = .scaleAspectFit
        self.pagesStack.addArrangedSubview(imageView)
      }
      self.setNeedsLayout()
      self.onLoadComplete(["numberOfPages": Int(count)])
      self.onPageChange(["page": 0])
    }
  }

  private func openURI(_ uri: String, password: String?, engine: OpaquePointer) -> OpaquePointer? {
    if uri.hasPrefix("file://"), let path = URL(string: uri)?.path {
      return docul_open_file(engine, path, password)
    }
    if uri.hasPrefix("/") {
      return docul_open_file(engine, uri, password)
    }
    // Remote URLs are downloaded by the networking layer (Phase 9); for now
    // report a stable file error instead of decoding the response as an image.
    return nil
  }

  private func renderPage(document: OpaquePointer, index: Int,
                          width: Int, height: Int) -> UIImage? {
    var params = docul_render_params()
    params.page_index = Int32(index)
    params.scale = 1
    params.use_target_size = 1
    params.width_px = Int32(width)
    params.height_px = Int32(height)
    params.rotation = 0
    params.flags = 0x01  // DOCUL_RENDER_ANNOTATIONS
    params.format = DOCUL_FMT_RGBA
    params.no_cache = 0

    guard let bitmap = docul_render_page(document, &params) else { return nil }
    defer { docul_bitmap_destroy(bitmap) }

    var info = docul_bitmap_info()
    guard docul_bitmap_get_info(bitmap, &info).code == DOCUL_OK else { return nil }

    var view: UnsafePointer<docul_pixel_view>?
    guard docul_bitmap_lock(bitmap, &view).code == DOCUL_OK, let view else { return nil }
    defer { docul_view_release(view) }

    let bytesPerRow = Int(view.pointee.stride)
    let byteCount = bytesPerRow * Int(view.pointee.height)
    let data = Data(bytes: view.pointee.data, count: byteCount)

    guard let provider = CGDataProvider(data: data as CFData) else { return nil }
    let bitmapInfo = CGBitmapInfo(rawValue: CGImageAlphaInfo.last.rawValue
      | CGBitmapInfo.byteOrder32Big.rawValue)
    guard let cgImage = CGImage(
      width: Int(view.pointee.width),
      height: Int(view.pointee.height),
      bitsPerComponent: 8,
      bitsPerPixel: 32,
      bytesPerRow: bytesPerRow,
      space: CGColorSpaceCreateDeviceRGB(),
      bitmapInfo: bitmapInfo,
      provider: provider,
      decode: nil,
      shouldInterpolate: true,
      intent: .defaultIntent
    ) else { return nil }
    return UIImage(cgImage: cgImage)
  }

  private func closeDocument() {
    generation += 1
    if let document {
      docul_document_close(document)
      self.document = nil
    }
    pageCount = 0
    pageSizes = []
  }

  deinit {
    if let document {
      docul_document_close(document)
    }
    DoculEngine.shared.releaseView()
  }
}
