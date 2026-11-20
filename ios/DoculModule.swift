import ExpoModulesCore
import UIKit

struct DoculSource: Record {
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
      Prop("drawingTool") { (view: DoculPdfView, tool: String?) in
        view.drawingTool = tool ?? "none"
      }
      Prop("drawingColor") { (view: DoculPdfView, color: String?) in
        view.drawingColor = UIColor(hexString: color ?? "#000000")
      }
      Prop("drawingWidth") { (view: DoculPdfView, width: Double?) in
        view.drawingWidth = CGFloat(width ?? 4)
      }
      Prop("undoCount") { (view: DoculPdfView, count: Int) in
        view.undo(count: count)
      }
      Events("onLoadComplete", "onPageChange", "onError", "onStroke")
    }
    View(DoculThumbnailView.self) {
      Prop("source") { (view: DoculThumbnailView, source: DoculSource) in
        view.source = source
        view.reload()
      }
      Prop("page") { (view: DoculThumbnailView, page: Int) in
        view.page = page
        view.reload()
      }
      Events("onLoadComplete", "onError")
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
    return String(decoding: raw.prefix { $0 != 0 }, as: UTF8.self)
  }
  return (Int32(bitPattern: result.code.rawValue), message)
}

// Maps bridge-level download failures to stable event codes. Core error
// codes (DOCUL_FILE=2, DOCUL_FORMAT=3, DOCUL_PASSWORD=4, ...) pass through
// unchanged; 200+ codes are reserved for the networking layer.
private func doculBridgeError(_ error: Error) -> (code: Int, message: String) {
  switch error {
  case DoculRemoteError.network(let message): return (200, message)
  case DoculRemoteError.cancelled: return (201, "download cancelled")
  case DoculRemoteError.invalidResponse(let status):
    return (202, "invalid response (HTTP \(status))")
  case DoculRemoteError.cache(let message): return (203, message)
  default: return (200, error.localizedDescription)
  }
}

// Opens a document from a DoculSource record. Returns nil for unsupported
// sources; throws DoculRemoteError for download failures. Core failures are
// reported through docul_last_error.
private func doculOpen(engine: OpaquePointer, source: DoculSource,
                       taskBox: DoculDownloadTaskBox) throws -> OpaquePointer? {
  if let data = source.data, let bytes = Data(base64Encoded: data) {
    return bytes.withUnsafeBytes { raw in
      docul_open_memory(engine, raw.baseAddress, raw.count, source.password)
    }
  }
  if source.uri.hasPrefix("https://"),
     let url = URL(string: source.uri) {
    let bytes = try DoculRemoteCache.shared.fetch(
      url: url, headers: source.headers ?? [:], taskBox: taskBox)
    return bytes.withUnsafeBytes { raw in
      docul_open_memory(engine, raw.baseAddress, raw.count, source.password)
    }
  }
  if source.uri.hasPrefix("file://"), let path = URL(string: source.uri)?.path {
    return docul_open_file(engine, path, source.password)
  }
  if source.uri.hasPrefix("/") {
    return docul_open_file(engine, source.uri, source.password)
  }
  return nil
}

// Converts a docul bitmap into a UIImage. The bitmap handle is left alive;
// the caller owns its destruction.
private func doculBitmapToImage(_ bitmap: OpaquePointer) -> UIImage? {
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

public final class DoculPdfView: ExpoView, UIScrollViewDelegate {
  private let scrollView = UIScrollView()
  private let contentView = UIView()
  private let statusLabel = UILabel()
  private let queue = DispatchQueue(label: "docul.render", qos: .userInitiated)
  private var generation = 0
  private var document: OpaquePointer?
  private var pageCount = 0
  private var pageSizes: [CGSize] = []
  private var pageFrames: [CGRect] = []
  private var pageSlots: [UIView] = []
  private var activeImageViews: [Int: UIImageView] = [:]
  private var recycledImageViews: [UIImageView] = []
  private var renderedPages = Set<Int>()
  private var renderingPages = Set<Int>()
  private var wantedPages = Set<Int>()
  private var lastReportedPage = -1
  private var lastLayoutWidth: CGFloat = 0
  private var downloadBox = DoculDownloadTaskBox()

  // Persistent strokes per page across slot recycling
  private var pageStrokes: [Int: [IosStroke]] = [:]
  private var activeDrawingOverlays: [Int: IosDrawingOverlayView] = [:]

  var drawingTool: String = "none" {
    didSet {
      // Give touches to the drawing overlays instead of the scroll view when
      // a tool is active. Without this, UIScrollView can delay or cancel the
      // overlay's touches before a stroke is finished.
      let drawing = drawingTool != "none"
      scrollView.isScrollEnabled = !drawing
      scrollView.panGestureRecognizer.isEnabled = !drawing
      scrollView.pinchGestureRecognizer?.isEnabled = !drawing
      scrollView.delaysContentTouches = !drawing
      scrollView.canCancelContentTouches = !drawing
      updateDrawingToolOnActiveOverlays()
    }
  }
  var drawingColor: UIColor = .black {
    didSet { updateDrawingToolOnActiveOverlays() }
  }
  var drawingWidth: CGFloat = 4 {
    didSet { updateDrawingToolOnActiveOverlays() }
  }
  private var lastUndoCount = 0

  func undo(count: Int) {
    guard count != lastUndoCount else { return }
    lastUndoCount = count
    // Find page with the latest stroke and remove it
    var latestPage = -1
    var latestStrokeId: Int = -1
    for (page, strokes) in pageStrokes where !strokes.isEmpty {
      if let last = strokes.last, last.id > latestStrokeId {
        latestStrokeId = last.id
        latestPage = page
      }
    }
    guard latestPage >= 0 else { return }
    pageStrokes[latestPage]?.removeLast()
    activeDrawingOverlays[latestPage]?.strokes = pageStrokes[latestPage] ?? []
  }

  private func updateDrawingToolOnActiveOverlays() {
    for overlay in activeDrawingOverlays.values {
      overlay.currentTool = drawingTool
      overlay.currentColor = drawingColor
      overlay.currentWidth = drawingWidth
      overlay.isUserInteractionEnabled = (drawingTool != "none")
    }
  }

  var maxZoom: CGFloat = 5 {
    didSet { scrollView.maximumZoomScale = maxZoom }
  }
  var onLoadComplete = EventDispatcher()
  var onPageChange = EventDispatcher()
  var onError = EventDispatcher()
  var onStroke = EventDispatcher()

  required init(appContext: AppContext? = nil) {
    super.init(appContext: appContext)
    DoculEngine.shared.acquireView()
    scrollView.delegate = self
    scrollView.minimumZoomScale = 1
    scrollView.maximumZoomScale = maxZoom
    scrollView.showsVerticalScrollIndicator = true
    contentView.backgroundColor = .white
    scrollView.addSubview(contentView)
    addSubview(scrollView)
    statusLabel.textAlignment = .center
    statusLabel.numberOfLines = 0
    statusLabel.textColor = .secondaryLabel
    addSubview(statusLabel)
    isAccessibilityElement = false
    accessibilityLabel = "PDF document"
  }

  override public func layoutSubviews() {
    super.layoutSubviews()
    scrollView.frame = bounds
    statusLabel.frame = bounds.insetBy(dx: 20, dy: 20)
    let width = max(bounds.width, 1)
    guard pageCount > 0 else { return }
    if abs(width - lastLayoutWidth) > 0.5 {
      lastLayoutWidth = width
      relayoutPages()
      invalidateRenderedPages()
      scheduleVisibleRenders()
    } else {
      scrollView.contentSize = contentView.bounds.size
    }
  }

  func open(source: DoculSource) {
    closeDocument()
    downloadBox = DoculDownloadTaskBox()
    statusLabel.text = source.uri.hasPrefix("http") ? "Downloading PDF..." : "Loading PDF..."
    generation += 1
    let ticket = generation

    guard let engine = DoculEngine.shared.handle else {
      onError(["code": 100, "message": "docul engine is not initialized"])
      return
    }

    queue.async { [weak self] in
      guard let self else { return }
      DoculEngine.shared.acquireOperation()
      defer { DoculEngine.shared.releaseOperation() }
      self.openDocument(engine: engine, source: source, ticket: ticket)
    }
  }

  private func openDocument(engine: OpaquePointer, source: DoculSource, ticket: Int) {
    let opened: OpaquePointer?
    do {
      opened = try doculOpen(engine: engine, source: source, taskBox: downloadBox)
    } catch {
      let mapped = doculBridgeError(error)
      DispatchQueue.main.async { [weak self] in
        guard let self, self.generation == ticket else { return }
        self.statusLabel.text = "Unable to load PDF"
        self.onError(["code": mapped.code, "message": mapped.message])
      }
      return
    }
    guard let document = opened else {
      let error = doculError()
      DispatchQueue.main.async { [weak self] in
        guard let self, self.generation == ticket else { return }
        self.statusLabel.text = "Unable to load PDF"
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
        self.statusLabel.text = "Unable to read PDF"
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

    DispatchQueue.main.async { [weak self] in
      let cleanupQueue = self?.queue ?? DispatchQueue.global(qos: .utility)
      guard let self, self.generation == ticket else {
        cleanupQueue.async {
          DoculEngine.shared.acquireOperation()
          defer { DoculEngine.shared.releaseOperation() }
          docul_document_close(document)
        }
        return
      }
      self.document = document
      self.pageCount = Int(count)
      self.pageSizes = sizes
      self.statusLabel.text = nil
      self.lastReportedPage = -1
      self.relayoutPages()
      self.onLoadComplete(["numberOfPages": Int(count)])
      self.onPageChange(["page": 0])
      self.scheduleVisibleRenders()
    }
  }

  // Lays out one UIImageView per page at the current unzoomed width. Images
  // are filled in lazily by scheduleVisibleRenders().
  private func relayoutPages() {
    let width = max(bounds.width, 1)
    var y: CGFloat = 0
    pageFrames = pageSizes.map { size in
      let height = size.width > 0 ? width * size.height / size.width : width * 1.414
      let frame = CGRect(x: 0, y: y, width: width, height: height)
      y += height + 8
      return frame
    }
    let totalHeight = y > 0 ? y - 8 : 0
    contentView.frame = CGRect(x: 0, y: 0, width: width, height: totalHeight)
    scrollView.contentSize = CGSize(width: width, height: totalHeight)

    activeImageViews.values.forEach { $0.removeFromSuperview() }
    recycledImageViews.append(contentsOf: activeImageViews.values)
    activeImageViews.removeAll()
    // The page slots are recreated below. Detach any drawing overlays and keep
    // their strokes; scheduleVisibleRenders() will attach fresh overlays to
    // the new slots with the saved strokes.
    for (index, overlay) in activeDrawingOverlays {
      pageStrokes[index] = overlay.strokes
      overlay.removeFromSuperview()
    }
    activeDrawingOverlays.removeAll()
    contentView.subviews.forEach { $0.removeFromSuperview() }
    pageSlots = pageFrames.enumerated().map { index, frame in
      let slot = UIView(frame: frame)
      slot.backgroundColor = .white
      slot.isAccessibilityElement = true
      slot.accessibilityLabel = "PDF page \(index + 1)"
      contentView.addSubview(slot)
      return slot
    }
  }

  private func invalidateRenderedPages() {
    renderedPages.removeAll()
    renderingPages.removeAll()
    wantedPages.removeAll()
    activeImageViews.values.forEach {
      $0.image = nil
      $0.removeFromSuperview()
      recycledImageViews.append($0)
    }
    activeImageViews.removeAll()
    for (index, overlay) in activeDrawingOverlays {
      pageStrokes[index] = overlay.strokes
      overlay.removeFromSuperview()
    }
    activeDrawingOverlays.removeAll()
  }

  // Renders pages intersecting the visible rect plus a one-viewport prefetch
  // margin, and evicts images that scrolled far out of range.
  private func scheduleVisibleRenders() {
    guard pageCount > 0, let document else { return }
    let zoom = max(scrollView.zoomScale, 0.01)
    let visible = CGRect(
      x: scrollView.contentOffset.x / zoom,
      y: scrollView.contentOffset.y / zoom,
      width: scrollView.bounds.width / zoom,
      height: scrollView.bounds.height / zoom
    )
    let margin = scrollView.bounds.height / zoom
    let expanded = visible.insetBy(dx: 0, dy: -margin)

    var needed = Set<Int>()
    for (index, frame) in pageFrames.enumerated() where frame.intersects(expanded) {
      needed.insert(index)
    }
    wantedPages = needed

    for index in renderedPages.subtracting(needed) {
      if let imageView = activeImageViews.removeValue(forKey: index) {
        imageView.image = nil
        imageView.removeFromSuperview()
        recycledImageViews.append(imageView)
      }
      if let overlay = activeDrawingOverlays.removeValue(forKey: index) {
        pageStrokes[index] = overlay.strokes
        overlay.removeFromSuperview()
      }
      renderedPages.remove(index)
    }

    let targetWidth = max(Int((max(bounds.width, 1) * zoom).rounded()), 1)
    for index in needed where !renderedPages.contains(index) && !renderingPages.contains(index) {
      renderingPages.insert(index)
      let frame = pageFrames[index]
      let targetHeight = max(Int((frame.height * CGFloat(targetWidth) / max(frame.width, 1)).rounded()), 1)
      let ticket = generation
      queue.async {
        guard self.generation == ticket else { return }
        DoculEngine.shared.acquireOperation()
        defer { DoculEngine.shared.releaseOperation() }
        let image = self.renderPage(document: document, index: index,
                                    width: targetWidth, height: targetHeight)
        DispatchQueue.main.async {
          self.renderingPages.remove(index)
          guard self.generation == ticket, self.wantedPages.contains(index),
                let image else { return }
          let slot = self.pageSlots[index]
          let imageView = self.recycledImageViews.popLast() ?? UIImageView()
          imageView.contentMode = .scaleToFill
          imageView.backgroundColor = .white
          imageView.frame = slot.bounds
          imageView.autoresizingMask = [.flexibleWidth, .flexibleHeight]
          imageView.image = image
          slot.addSubview(imageView)
          self.activeImageViews[index] = imageView
          self.renderedPages.insert(index)

          // Attach or update the DrawingOverlayView on top of the imageView
          let overlay: IosDrawingOverlayView
          if let existing = self.activeDrawingOverlays[index] {
            overlay = existing
            if existing.superview !== slot {
              existing.removeFromSuperview()
              existing.frame = slot.bounds
              slot.addSubview(existing)
            }
            slot.bringSubviewToFront(existing)
          } else {
            let newOverlay = IosDrawingOverlayView(frame: slot.bounds)
            newOverlay.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            newOverlay.strokes = self.pageStrokes[index] ?? []
            newOverlay.onStrokeEnded = { [weak self] updatedStrokes in
              guard let self else { return }
              self.pageStrokes[index] = updatedStrokes
              self.onStroke(["page": index, "strokeCount": updatedStrokes.count])
            }
            slot.addSubview(newOverlay)
            self.activeDrawingOverlays[index] = newOverlay
            overlay = newOverlay
          }
          overlay.currentTool = self.drawingTool
          overlay.currentColor = self.drawingColor
          overlay.currentWidth = self.drawingWidth
          overlay.isUserInteractionEnabled = (self.drawingTool != "none")
        }
      }
    }
  }

  private func updateVisiblePage() {
    guard pageCount > 0 else { return }
    let zoom = max(scrollView.zoomScale, 0.01)
    let visibleTop = scrollView.contentOffset.y / zoom + 1
    var page = 0
    for (index, frame) in pageFrames.enumerated() {
      if frame.maxY > visibleTop { page = index; break }
      page = index
    }
    if page != lastReportedPage {
      lastReportedPage = page
      onPageChange(["page": page])
    }
  }

  // MARK: - UIScrollViewDelegate

  public func viewForZooming(in scrollView: UIScrollView) -> UIView? {
    contentView
  }

  public func scrollViewDidScroll(_ scrollView: UIScrollView) {
    updateVisiblePage()
    scheduleVisibleRenders()
  }

  public func scrollViewDidEndZooming(_ scrollView: UIScrollView, with view: UIView?, atScale scale: CGFloat) {
    // Re-render visible pages at the new resolution so zoomed pages stay sharp.
    invalidateRenderedPages()
    scheduleVisibleRenders()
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

    guard let bitmap = docul_render_page_progressive(document, &params, nil, nil) else {
      return nil
    }
    defer { docul_bitmap_destroy(bitmap) }
    return doculBitmapToImage(bitmap)
  }

  private func closeDocument() {
    generation += 1
    downloadBox.cancel()
    if let document {
      self.document = nil
      queue.async {
        DoculEngine.shared.acquireOperation()
        defer { DoculEngine.shared.releaseOperation() }
        docul_document_close(document)
      }
    }
    pageCount = 0
    pageSizes = []
    pageFrames = []
    pageSlots = []
    activeImageViews.removeAll()
    recycledImageViews.removeAll()
    activeDrawingOverlays.values.forEach { $0.removeFromSuperview() }
    activeDrawingOverlays.removeAll()
    pageStrokes.removeAll()
    renderedPages.removeAll()
    renderingPages.removeAll()
    wantedPages.removeAll()
    lastReportedPage = -1
    lastLayoutWidth = 0
    contentView.subviews.forEach { $0.removeFromSuperview() }
    scrollView.zoomScale = 1
    scrollView.contentSize = .zero
  }

  deinit {
    if let document {
      queue.sync {
        DoculEngine.shared.acquireOperation()
        defer { DoculEngine.shared.releaseOperation() }
        docul_document_close(document)
      }
    }
    DoculEngine.shared.releaseView()
  }
}

public final class DoculThumbnailView: ExpoView {
  private let imageView = UIImageView()
  private let queue = DispatchQueue(label: "docul.thumbnail", qos: .userInitiated)
  private var generation = 0
  private var downloadBox = DoculDownloadTaskBox()

  var source: DoculSource?
  var page: Int = 0
  var onLoadComplete = EventDispatcher()
  var onError = EventDispatcher()

  required init(appContext: AppContext? = nil) {
    super.init(appContext: appContext)
    DoculEngine.shared.acquireView()
    imageView.contentMode = .scaleAspectFit
    imageView.backgroundColor = .white
    addSubview(imageView)
  }

  override public func layoutSubviews() {
    super.layoutSubviews()
    imageView.frame = bounds
  }

  func reload() {
    guard let source else { return }
    closeDocument()
    downloadBox = DoculDownloadTaskBox()
    generation += 1
    let ticket = generation
    let page = self.page
    // UIKit geometry must be read on the main thread; reload() is called from
    // the prop setter.
    let edge = UInt32(max(max(bounds.width, bounds.height), 1))

    guard let engine = DoculEngine.shared.handle else {
      onError(["code": 100, "message": "docul engine is not initialized"])
      return
    }

    queue.async { [weak self] in
      guard let self else { return }
      DoculEngine.shared.acquireOperation()
      defer { DoculEngine.shared.releaseOperation() }

      let opened: OpaquePointer?
      do {
        opened = try doculOpen(engine: engine, source: source, taskBox: downloadBox)
      } catch {
        let mapped = doculBridgeError(error)
        DispatchQueue.main.async { [weak self] in
          guard let self, self.generation == ticket else { return }
          self.onError(["code": mapped.code, "message": mapped.message])
        }
        return
      }
      guard let document = opened else {
        let error = doculError()
        DispatchQueue.main.async { [weak self] in
          guard let self, self.generation == ticket else { return }
          self.onError(["code": error.code, "message": error.message])
        }
        return
      }
      defer { docul_document_close(document) }

      var count: Int32 = 0
      guard docul_get_page_count(document, &count).code == DOCUL_OK, count > 0 else {
        let error = doculError()
        DispatchQueue.main.async { [weak self] in
          guard let self, self.generation == ticket else { return }
          self.onError(["code": error.code, "message": error.message])
        }
        return
      }
      guard page >= 0, page < Int(count) else {
        DispatchQueue.main.async { [weak self] in
          guard let self, self.generation == ticket else { return }
          self.onError(["code": 104, "message": "page index out of range"])
        }
        return
      }

      // docul_render_thumbnail keeps the page aspect inside maxEdge.
      guard let bitmap = docul_render_thumbnail(document, Int32(page), edge, DOCUL_FMT_RGBA) else {
        let error = doculError()
        DispatchQueue.main.async { [weak self] in
          guard let self, self.generation == ticket else { return }
          self.onError(["code": error.code, "message": error.message])
        }
        return
      }
      defer { docul_bitmap_destroy(bitmap) }
      let image = doculBitmapToImage(bitmap)

      DispatchQueue.main.async { [weak self] in
        guard let self, self.generation == ticket else { return }
        self.imageView.image = image
        self.onLoadComplete(["page": page])
      }
    }
  }

  private func closeDocument() {
    generation += 1
    downloadBox.cancel()
    imageView.image = nil
  }

  deinit {
    DoculEngine.shared.releaseView()
  }
}

// MARK: - Drawing & Annotations Support (iOS / Swift)

struct IosStroke {
  let id: Int
  let path: UIBezierPath
  let color: UIColor
  let width: CGFloat
  let isHighlight: Bool
}

final class IosDrawingOverlayView: UIView {
  private static var nextStrokeId = 1

  var strokes: [IosStroke] = [] {
    didSet { setNeedsDisplay() }
  }
  var currentTool: String = "pen"
  var currentColor: UIColor = .black
  var currentWidth: CGFloat = 4
  var onStrokeEnded: (([IosStroke]) -> Void)?

  private var currentPath: UIBezierPath?

  override init(frame: CGRect) {
    super.init(frame: frame)
    backgroundColor = .clear
    isOpaque = false
  }

  required init?(coder: NSCoder) {
    super.init(coder: coder)
    backgroundColor = .clear
    isOpaque = false
  }

  override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
    guard currentTool != "none", let point = touches.first?.location(in: self) else { return }
    let path = UIBezierPath()
    path.lineCapStyle = .round
    path.lineJoinStyle = .round
    path.move(to: point)
    currentPath = path
    setNeedsDisplay()
  }

  override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
    guard let point = touches.first?.location(in: self), let path = currentPath else { return }
    path.addLine(to: point)
    setNeedsDisplay()
  }

  override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
    guard let path = currentPath else { return }
    if currentTool == "eraser" {
      eraseNear(path: path)
    } else {
      let isHl = (currentTool == "highlighter")
      let color = isHl ? currentColor.withAlphaComponent(0.35) : currentColor
      let width = isHl ? currentWidth * 5.0 : currentWidth
      IosDrawingOverlayView.nextStrokeId += 1
      let stroke = IosStroke(
        id: IosDrawingOverlayView.nextStrokeId,
        path: path,
        color: color,
        width: width,
        isHighlight: isHl
      )
      strokes.append(stroke)
    }
    currentPath = nil
    setNeedsDisplay()
    onStrokeEnded?(strokes)
  }

  override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
    currentPath = nil
    setNeedsDisplay()
  }

  private func eraseNear(path: UIBezierPath) {
    let eraserRect = path.bounds.insetBy(dx: -15, dy: -15)
    strokes.removeAll { $0.path.bounds.intersects(eraserRect) }
  }

  override func draw(_ rect: CGRect) {
    super.draw(rect)
    for stroke in strokes {
      stroke.color.setStroke()
      stroke.path.lineWidth = stroke.width
      stroke.path.stroke()
    }
    if let current = currentPath, currentTool != "eraser" {
      let isHl = (currentTool == "highlighter")
      let color = isHl ? currentColor.withAlphaComponent(0.35) : currentColor
      let width = isHl ? currentWidth * 5.0 : currentWidth
      color.setStroke()
      current.lineWidth = width
      current.stroke()
    }
  }
}

// MARK: - Color Parsing Helper

extension UIColor {
  convenience init(hexString: String) {
    var hex = hexString.trimmingCharacters(in: .whitespacesAndNewlines).uppercased()
    if hex.hasPrefix("#") { hex.remove(at: hex.startIndex) }
    var rgbValue: UInt64 = 0
    Scanner(string: hex).scanHexInt64(&rgbValue)
    if hex.count == 8 {
      self.init(
        red: CGFloat((rgbValue & 0xFF000000) >> 24) / 255.0,
        green: CGFloat((rgbValue & 0x00FF0000) >> 16) / 255.0,
        blue: CGFloat((rgbValue & 0x0000FF00) >> 8) / 255.0,
        alpha: CGFloat(rgbValue & 0x000000FF) / 255.0
      )
    } else {
      self.init(
        red: CGFloat((rgbValue & 0xFF0000) >> 16) / 255.0,
        green: CGFloat((rgbValue & 0x00FF00) >> 8) / 255.0,
        blue: CGFloat(rgbValue & 0x0000FF) / 255.0,
        alpha: 1.0
      )
    }
  }
}

