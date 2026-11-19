package expo.modules.docul

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PorterDuff
import android.graphics.PorterDuffXfermode
import android.os.Handler
import android.os.Looper
import android.util.Base64
import android.view.MotionEvent
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.ScrollView
import android.widget.TextView
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import expo.modules.kotlin.modules.Module
import expo.modules.kotlin.modules.ModuleDefinition
import expo.modules.kotlin.viewevent.EventDispatcher
import expo.modules.kotlin.views.ExpoView
import android.net.Uri
import java.net.URI
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicLong
import java.util.concurrent.atomic.AtomicReference
import java.net.HttpURLConnection

class DoculModule : Module() {
  override fun definition() = ModuleDefinition {
    Name("Docul")
    OnCreate {
      DoculEngine.ensureCreated()
    }
    OnDestroy {
      DoculEngine.destroy()
    }
    View(DoculPdfView::class) {
      Events("onLoadComplete", "onPageChange", "onError", "onStroke")
      Prop("source") { view: DoculPdfView, source: Map<String, Any?> ->
        view.open(
          uri = source["uri"] as? String,
          password = source["password"] as? String,
          data = source["data"] as? String,
          headers = sourceHeaders(source),
        )
      }
      Prop("maxZoom") { view: DoculPdfView, value: Double? ->
        view.maxZoom = (value ?: 5.0).toFloat()
      }
      Prop("drawingTool") { view: DoculPdfView, tool: String? ->
        view.drawingTool = tool ?: "none"
      }
      Prop("drawingColor") { view: DoculPdfView, color: String? ->
        view.drawingColor = parseColor(color)
      }
      Prop("drawingWidth") { view: DoculPdfView, width: Double? ->
        view.drawingWidth = (width ?: 4.0).toFloat()
      }
      Prop("undoCount") { view: DoculPdfView, count: Int ->
        view.undo(count)
      }
    }
    View(DoculThumbnailView::class) {
      Events("onLoadComplete", "onError")
      Prop("source") { view: DoculThumbnailView, source: Map<String, Any?> ->
        view.setSource(source)
      }
      Prop("page") { view: DoculThumbnailView, page: Int ->
        view.setPage(page)
      }
    }
  }
}

private fun parseColor(hex: String?): Int {
  if (hex == null) return Color.BLACK
  return try { Color.parseColor(hex) } catch (_: Exception) { Color.BLACK }
}

// Process-wide engine handle shared by every DoculPdfView. The C ABI engine
// owns the PDFium library lifecycle and the per-engine caches.
internal object DoculEngine {
  @Volatile var handle: Long = 0
    private set
  private val lock = Any()
  private var activeViews = 0
  private var activeOperations = 0
  private var shutdownRequested = false

  fun ensureCreated() {
    synchronized(lock) {
      shutdownRequested = false
      if (handle == 0L) handle = DoculNative.createEngine()
    }
  }

  fun acquireView() {
    synchronized(lock) {
      ensureCreated()
      activeViews++
    }
  }

  fun releaseView() {
    synchronized(lock) {
      activeViews = (activeViews - 1).coerceAtLeast(0)
      destroyIfIdle()
    }
  }

  fun acquireOperation() {
    synchronized(lock) { activeOperations++ }
  }

  fun releaseOperation() {
    synchronized(lock) {
      activeOperations = (activeOperations - 1).coerceAtLeast(0)
      destroyIfIdle()
    }
  }

  fun destroy() {
    synchronized(lock) {
      shutdownRequested = true
      destroyIfIdle()
    }
  }

  private fun destroyIfIdle() {
    if (shutdownRequested && activeViews == 0 && activeOperations == 0 && handle != 0L) {
      DoculNative.destroyEngine(handle)
      handle = 0
      shutdownRequested = false
    }
  }
}

// Converts a docul bitmap handle into an Android Bitmap. The native handle is
// destroyed by the caller.
private fun doculBitmapToAndroid(handle: Long): Bitmap? {
  val info = DoculNative.bitmapInfo(handle) ?: return null
  val width = info[0]
  val height = info[1]
  val stride = info[2]
  val pixels = DoculNative.copyBitmapPixels(handle) ?: return null
  val bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
  if (stride == width * 4) {
    bitmap.copyPixelsFromBuffer(java.nio.ByteBuffer.wrap(pixels))
  } else {
    // Strided rows: repack tightly before uploading.
    val packed = ByteArray(width * height * 4)
    for (row in 0 until height) {
      System.arraycopy(pixels, row * stride, packed, row * width * 4, width * 4)
    }
    bitmap.copyPixelsFromBuffer(java.nio.ByteBuffer.wrap(packed))
  }
  return bitmap
}

private fun readContentUri(context: android.content.Context, uri: String): ByteArray? {
  return try {
    context.contentResolver.openInputStream(Uri.parse(uri))?.use { stream ->
      val buffer = java.io.ByteArrayOutputStream()
      val chunk = ByteArray(64 * 1024)
      while (true) {
        val read = stream.read(chunk)
        if (read < 0) break
        buffer.write(chunk, 0, read)
      }
      buffer.toByteArray()
    }
  } catch (_: Exception) {
    null
  }
}

private fun resolveLocalPath(uri: String): String? {
  return try {
    when {
      uri.startsWith("file://") -> Uri.parse(uri).path ?: uri.removePrefix("file://")
      uri.startsWith("/") -> uri
      else -> null
    }
  } catch (_: Exception) {
    if (uri.startsWith("file://")) uri.removePrefix("file://") else null
  }
}

// Simple HTTP fetch for local/dev sources (e.g. Metro bundler http://localhost).
// No caching, no redirect limit — intentionally minimal.
private fun fetchHttp(
  url: String,
  headers: Map<String, String>,
  connectionRef: AtomicReference<HttpURLConnection?>,
  isCancelled: () -> Boolean,
): ByteArray {
  val connection = java.net.URL(url).openConnection() as HttpURLConnection
  connectionRef.set(connection)
  try {
    connection.requestMethod = "GET"
    connection.connectTimeout = 15_000
    connection.readTimeout = 30_000
    headers.forEach { (k, v) -> connection.setRequestProperty(k, v) }
    connection.connect()
    if (isCancelled()) throw DoculRemoteException.Cancelled()
    val code = connection.responseCode
    if (code !in 200..299) throw DoculRemoteException.InvalidResponse(code)
    val bytes = connection.inputStream.use { it.readBytes() }
    if (isCancelled()) throw DoculRemoteException.Cancelled()
    return bytes
  } finally {
    connectionRef.set(null)
    connection.disconnect()
  }
}

// Extracts the optional headers map from a source record.
private fun sourceHeaders(source: Map<String, Any?>): Map<String, String> {
  val raw = source["headers"] as? Map<*, *> ?: return emptyMap()
  return raw.entries.mapNotNull { entry ->
    val name = entry.key as? String
    val value = entry.value as? String
    if (name != null && value != null) name to value else null
  }.toMap()
}

// Maps bridge-level download failures to stable event codes. Core error
// codes (DOCUL_FILE=2, DOCUL_FORMAT=3, DOCUL_PASSWORD=4, ...) pass through
// unchanged; 200+ codes are reserved for the networking layer.
private fun remoteErrorCode(error: DoculRemoteException): Int = when (error) {
  is DoculRemoteException.Network -> 200
  is DoculRemoteException.Cancelled -> 201
  is DoculRemoteException.InvalidResponse -> 202
  is DoculRemoteException.Cache -> 203
}

// Opens a document through the docul C ABI. Returns null for unsupported
// sources, 0 for native failures (see DoculNative.lastError*), and throws
// DoculRemoteException for download failures.
private fun openDoculDocument(
  context: android.content.Context,
  engine: Long,
  uri: String?,
  password: String?,
  data: String?,
  headers: Map<String, String>,
  connectionRef: AtomicReference<HttpURLConnection?>,
  isCancelled: () -> Boolean,
): Long? {
  return when {
    !data.isNullOrBlank() ->
      DoculNative.openMemory(engine, Base64.decode(data, Base64.DEFAULT), password)
    uri != null && uri.startsWith("https://") -> {
      val bytes = DoculRemoteCache.fetch(
        context, uri, headers, connectionRef, isCancelled)
      DoculNative.openMemory(engine, bytes, password)
    }
    uri != null && uri.startsWith("http://") -> {
      // http:// is allowed for local/dev sources only (e.g. Metro bundler).
      val bytes = fetchHttp(uri, headers, connectionRef, isCancelled)
      DoculNative.openMemory(engine, bytes, password)
    }
    uri != null && uri.startsWith("content://") -> {
      val bytes = readContentUri(context, uri) ?: return null
      DoculNative.openMemory(engine, bytes, password)
    }
    else -> {
      val path = uri?.let { resolveLocalPath(it) } ?: return null
      DoculNative.openFile(engine, path, password)
    }
  }
}

class DoculPdfView(context: android.content.Context, appContext: expo.modules.kotlin.AppContext) :
  ExpoView(context, appContext) {
  override val shouldUseAndroidLayout = true

  private val onLoadComplete by EventDispatcher()
  private val onPageChange by EventDispatcher()
  private val onError by EventDispatcher()
  private val onStroke by EventDispatcher()

  private val mainHandler = Handler(Looper.getMainLooper())
  private val executor: ExecutorService = Executors.newSingleThreadExecutor()
  private val generation = AtomicLong(0)

  private val scrollView = ScrollView(context)
  private val pagesContainer = VirtualPageContainer(context)
  private val statusLabel = TextView(context)

  private var document: Long = 0
  private var pageCount: Int = 0
  private var pageSizes: Array<FloatArray?> = emptyArray()
  private var pageHeights = IntArray(0)
  private var baseWidth = 0
  private var zoomScale = 1f
  private var gestureScale = 1f
  private val renderedPages = mutableSetOf<Int>()
  private val renderedBitmaps = mutableMapOf<Int, Bitmap>()
  private val renderingPages = mutableSetOf<Int>()
  private val wantedPages = mutableSetOf<Int>()
  private var lastReportedPage = -1
  private val activeConnection = AtomicReference<HttpURLConnection?>()
  @Volatile private var downloadCancelled = false

  // Drawing state
  var maxZoom: Float = 5f
  var drawingTool: String = "none"   // "none", "pen", "highlighter", "eraser"
  var drawingColor: Int = Color.BLACK
  var drawingWidth: Float = 4f
  private var lastUndoCount = 0

  fun undo(count: Int) {
    if (count != lastUndoCount) {
      lastUndoCount = count
      pagesContainer.undoLastStroke()
    }
  }

  private val scaleDetector = android.view.ScaleGestureDetector(
    context,
    object : android.view.ScaleGestureDetector.SimpleOnScaleGestureListener() {
      override fun onScale(detector: android.view.ScaleGestureDetector): Boolean {
        val total = (zoomScale * gestureScale * detector.scaleFactor)
          .coerceIn(1f, maxZoom)
        gestureScale = total / zoomScale
        pagesContainer.scaleX = gestureScale
        pagesContainer.scaleY = gestureScale
        return true
      }

      override fun onScaleEnd(detector: android.view.ScaleGestureDetector) {
        commitZoom()
      }
    },
  )

  init {
    setBackgroundColor(Color.WHITE)
    pagesContainer.pivotX = 0f
    pagesContainer.pivotY = 0f
    scrollView.isFillViewport = true
    scrollView.addView(pagesContainer, ViewGroup.LayoutParams(
      ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT
    ))
    addView(scrollView, LayoutParams(
      LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT
    ))
    statusLabel.gravity = Gravity.CENTER
    statusLabel.setTextColor(Color.DKGRAY)
    statusLabel.visibility = View.GONE
    addView(statusLabel, LayoutParams(
      LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT
    ))
    // Forward touch events: drawing if tool active, else pinch-zoom / scroll.
    scrollView.setOnTouchListener { _, event ->
      if (drawingTool != "none") {
        // Translate scroll-relative coords to pagesContainer coords.
        val ex = event.x + scrollView.scrollX
        val ey = event.y + scrollView.scrollY
        val consumed = pagesContainer.onDrawingTouch(event, ex, ey,
          drawingTool, drawingColor, drawingWidth, zoomScale) { page, strokeCount ->
          onStroke(mapOf("page" to page, "strokeCount" to strokeCount))
        }
        if (consumed) return@setOnTouchListener true
      }
      scaleDetector.onTouchEvent(event)
      false
    }
    scrollView.setOnScrollChangeListener { _, _, scrollY, _, _ ->
      updateVisiblePage()
      scheduleVisiblePages()
    }
    DoculEngine.acquireView()
  }

  override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
    super.onMeasure(widthMeasureSpec, heightMeasureSpec)
    scrollView.measure(widthMeasureSpec, heightMeasureSpec)
    statusLabel.measure(widthMeasureSpec, heightMeasureSpec)
  }

  override fun onLayout(changed: Boolean, left: Int, top: Int, right: Int, bottom: Int) {
    super.onLayout(changed, left, top, right, bottom)
    val w = right - left
    val h = bottom - top
    scrollView.layout(0, 0, w, h)
    statusLabel.layout(0, 0, w, h)
  }

  fun open(
    uri: String?,
    password: String?,
    data: String? = null,
    headers: Map<String, String> = emptyMap(),
  ) {
    closeDocument()
    downloadCancelled = false
    val ticket = generation.get()
    statusLabel.text = if (uri?.startsWith("http") == true) {
      "Downloading PDF..."
    } else {
      "Loading PDF..."
    }
    statusLabel.visibility = View.VISIBLE

    if (uri.isNullOrBlank() && data.isNullOrBlank()) {
      onError(mapOf("code" to 102, "message" to "source URI or data is invalid"))
      return
    }

    DoculEngine.ensureCreated()
    executor.execute {
      DoculEngine.acquireOperation()
      try {
        openAndRender(ticket, uri, password, data, headers)
      } catch (t: Throwable) {
        if (ticket == generation.get()) {
          postError(ticket, 1, t.message ?: "unknown native error")
        }
      } finally {
        DoculEngine.releaseOperation()
      }
    }
  }

  private fun openAndRender(
    ticket: Long,
    uri: String?,
    password: String?,
    data: String?,
    headers: Map<String, String>,
  ) {
    val engine = DoculEngine.handle
    if (engine == 0L) {
      postError(ticket, 100, "docul engine is not initialized")
      return
    }

    val doc = try {
      openDoculDocument(
        context, engine, uri, password, data, headers,
        activeConnection, { downloadCancelled },
      )
    } catch (e: DoculRemoteException) {
      postError(ticket, remoteErrorCode(e), e.message ?: "download failed")
      return
    }
    if (doc == null) {
      postError(ticket, 2, "unsupported source: ${uri ?: "inline data"}")
      return
    }
    if (doc == 0L) {
      postError(ticket, DoculNative.lastErrorCode(), DoculNative.lastErrorMessage())
      return
    }

    val count = DoculNative.getPageCount(doc)
    if (count <= 0) {
      DoculNative.closeDocument(doc)
      postError(ticket, DoculNative.lastErrorCode(), DoculNative.lastErrorMessage())
      return
    }

    val sizes = Array(count) { index -> DoculNative.getPageSize(doc, index) }

    mainHandler.post {
      if (ticket != generation.get()) {
        DoculNative.closeDocument(doc)
        return@post
      }
      setupDocument(doc, count, sizes)
    }
  }

  // Installs page placeholders and kicks off lazy rendering. Runs on main.
  private fun setupDocument(doc: Long, count: Int, sizes: Array<FloatArray?>) {
    document = doc
    pageCount = count
    pageSizes = sizes
    statusLabel.visibility = View.GONE
    baseWidth = width.takeIf { it > 0 } ?: 1080
    zoomScale = 1f
    gestureScale = 1f
    pagesContainer.scaleX = 1f
    pagesContainer.scaleY = 1f
    lastReportedPage = -1

    pageHeights = IntArray(count) { index ->
      val size = sizes[index]
      if (size != null && size[0] > 0f && size[1] > 0f) {
        (baseWidth * size[1] / size[0]).toInt().coerceAtLeast(1)
      } else {
        (baseWidth * 1.414f).toInt().coerceAtLeast(1)
      }
    }

    pagesContainer.setPageModel(pageHeights, baseWidth, zoomScale)
    renderedPages.clear()
    renderedBitmaps.clear()
    renderingPages.clear()
    wantedPages.clear()

    applyZoomLayout()
    onLoadComplete(mapOf("numberOfPages" to count))
    onPageChange(mapOf("page" to 0))
    scheduleVisiblePages()
  }

  private fun applyZoomLayout() {
    pagesContainer.setPageModel(pageHeights, baseWidth, zoomScale)
  }

  private fun commitZoom() {
    val committed = (zoomScale * gestureScale).coerceIn(1f, maxZoom)
    zoomScale = committed
    gestureScale = 1f
    pagesContainer.scaleX = 1f
    pagesContainer.scaleY = 1f
    applyZoomLayout()
    invalidateRenderedPages()
    scheduleVisiblePages()
  }

  private fun invalidateRenderedPages() {
    wantedPages.clear()
    renderedBitmaps.values.forEach { it.recycleIfSafe() }
    renderedBitmaps.clear()
    renderedPages.clear()
    pagesContainer.clearBitmaps()
  }

  // Renders pages intersecting the viewport plus a one-viewport prefetch
  // margin, and evicts bitmaps that scrolled far out of range. Main thread.
  private fun scheduleVisiblePages() {
    if (pageCount == 0 || document == 0L) return
    val viewport = scrollView.height.coerceAtLeast(1)
    val visibleTop = scrollView.scrollY - viewport
    val visibleBottom = scrollView.scrollY + viewport * 2

    var y = 0f
    val needed = mutableSetOf<Int>()
    for (index in 0 until pageCount) {
      val height = pageHeights[index] * zoomScale + 8f
      if (y + height >= visibleTop && y <= visibleBottom) needed.add(index)
      y += height
    }
    val active = pagesContainer.setVisiblePages(needed)
    wantedPages.clear()
    wantedPages.addAll(active)

    val evicted = renderedPages - active
    for (index in evicted) {
      renderedBitmaps.remove(index)?.recycleIfSafe()
      pagesContainer.clearBitmap(index)
      renderedPages.remove(index)
    }

    val targetWidth = (baseWidth * zoomScale).toInt().coerceAtLeast(1)
    for (index in active) {
      if (renderedPages.contains(index) || renderingPages.contains(index)) continue
      val size = pageSizes[index]
      if (size == null || size[0] <= 0f || size[1] <= 0f) continue
      renderingPages.add(index)
      val targetHeight = (targetWidth * size[1] / size[0]).toInt().coerceAtLeast(1)
      val doc = document
      val ticket = generation.get()
      executor.execute {
        if (ticket != generation.get()) {
          mainHandler.post { renderingPages.remove(index) }
          return@execute
        }
        DoculEngine.acquireOperation()
        val bitmap = try {
          var handle = DoculNative.renderPageProgressive(
            doc, index, targetWidth, targetHeight, 1
          )
          if (handle == 0L) {
            handle = DoculNative.renderPage(doc, index, targetWidth, targetHeight, 1)
          }
          if (handle != 0L) {
            doculBitmapToAndroid(handle).also { DoculNative.destroyBitmap(handle) }
          } else {
            null
          }
        } finally {
          DoculEngine.releaseOperation()
        }
        mainHandler.post {
          renderingPages.remove(index)
          if (ticket != generation.get() || !wantedPages.contains(index)) {
            bitmap?.recycle()
            return@post
          }
          if (bitmap != null) {
            renderedBitmaps.remove(index)?.recycleIfSafe()
            renderedBitmaps[index] = bitmap
            pagesContainer.setBitmap(index, bitmap)
            renderedPages.add(index)
          }
        }
      }
    }
  }

  private fun updateVisiblePage() {
    if (pageCount == 0) return
    val viewportCenter = scrollView.scrollY + scrollView.height / 2f
    var y = 0f
    var page = 0
    for (index in 0 until pageCount) {
      val height = pageHeights[index] * zoomScale + 8f
      if (y + height >= viewportCenter) {
        page = index
        break
      }
      y += height
      page = index
    }
    if (page != lastReportedPage) {
      lastReportedPage = page
      onPageChange(mapOf("page" to page))
    }
  }

  override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
    super.onSizeChanged(w, h, oldw, oldh)
    if (w > 0 && w != baseWidth && pageCount > 0) {
      baseWidth = w
      applyZoomLayout()
      invalidateRenderedPages()
      scheduleVisiblePages()
    }
  }

  private fun postError(ticket: Long, code: Int, message: String) {
    mainHandler.post {
      if (ticket == generation.get()) {
        statusLabel.text = message
        statusLabel.visibility = View.VISIBLE
        onError(mapOf("code" to code, "message" to message))
      }
    }
  }

  private fun closeDocument() {
    generation.incrementAndGet()
    downloadCancelled = true
    activeConnection.get()?.disconnect()
    if (document != 0L) {
      val oldDocument = document
      document = 0
      executor.execute {
        DoculEngine.acquireOperation()
        try {
          DoculNative.closeDocument(oldDocument)
        } finally {
          DoculEngine.releaseOperation()
        }
      }
    }
    pageCount = 0
    pageSizes = emptyArray()
    pageHeights = IntArray(0)
    renderedPages.clear()
    renderedBitmaps.values.forEach { it.recycleIfSafe() }
    renderedBitmaps.clear()
    renderingPages.clear()
    wantedPages.clear()
    lastReportedPage = -1
    zoomScale = 1f
    gestureScale = 1f
    pagesContainer.clearPages()
    pagesContainer.scaleX = 1f
    pagesContainer.scaleY = 1f
  }

  private fun Bitmap.recycleIfSafe() {
    if (!isRecycled) recycle()
  }

  /**
   * Keeps the document's full virtual height, but only attaches a bounded number
   * of page slots near the viewport. Each slot is a FrameLayout containing:
   *   - an ImageView with the rendered PDF bitmap
   *   - a DrawingOverlayView for freehand strokes on that page
   * Strokes persist in a per-page list even when slots are recycled.
   */
  private class VirtualPageContainer(context: android.content.Context) : ViewGroup(context) {
    private val bgPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
      color = Color.rgb(230, 230, 232)
    }
    private val shadowPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
      color = Color.argb(40, 0, 0, 0)
    }

    // Slot pool: each slot is a FrameLayout with imageView + overlay
    private data class Slot(
      val frame: FrameLayout,
      val imageView: ImageView,
      val overlay: DrawingOverlayView,
      var page: Int = -1,
    )
    private val slots = ArrayList<Slot>()
    private val pageToSlot = HashMap<Int, Slot>()

    // Persistent per-page strokes survive recycling
    private val pageStrokes = HashMap<Int, MutableList<DrawingOverlayView.Stroke>>()

    private var heights = IntArray(0)
    private var contentWidth = 1
    private var zoom = 1f
    private val gap = 16
    private val poolSize = 6
    private val cornerRadius = 8f

    init { setWillNotDraw(false) }

    // ── public API ──────────────────────────────────────────────────────────

    fun setPageModel(pageHeights: IntArray, width: Int, scale: Float) {
      clearPages()
      heights = pageHeights.copyOf()
      contentWidth = (width * scale).toInt().coerceAtLeast(1)
      zoom = scale
      requestLayout()
      invalidate()
    }

    fun setVisiblePages(pages: Set<Int>): Set<Int> {
      val active = pages.filter { it in heights.indices }.sorted().take(poolSize).toSet()
      pageToSlot.keys.toList().filter { it !in active }.forEach { unbind(it) }
      active.forEach { page -> if (!pageToSlot.containsKey(page)) bind(page) }
      requestLayout()
      invalidate()
      return active
    }

    fun setBitmap(page: Int, bitmap: Bitmap) {
      val slot = pageToSlot[page] ?: return
      slot.imageView.setImageBitmap(bitmap)
      slot.imageView.invalidate()
      invalidate()
    }

    fun clearBitmap(page: Int) { pageToSlot[page]?.imageView?.setImageDrawable(null) }
    fun clearBitmaps() { slots.forEach { it.imageView.setImageDrawable(null) } }

    fun clearPages() {
      slots.forEach { it.imageView.setImageDrawable(null) }
      pageToSlot.clear()
      slots.clear()
      removeAllViews()
      heights = IntArray(0)
      requestLayout()
      invalidate()
    }

    /** Route touch event into the correct page overlay. Returns true if consumed. */
    fun onDrawingTouch(
      event: MotionEvent,
      ex: Float, ey: Float,
      tool: String, color: Int, width: Float, zoom: Float,
      onStroke: (page: Int, strokeCount: Int) -> Unit,
    ): Boolean {
      val page = pageAtY(ey.toInt()) ?: return false
      val top = pageTop(page)
      val localY = ey - top
      val slot = pageToSlot[page] ?: return false
      return slot.overlay.onDrawingTouch(event, ex, localY, tool, color, width) {
        val list = pageStrokes.getOrPut(page) { mutableListOf() }
        list.addAll(slot.overlay.strokes)
        onStroke(page, list.size)
      }
    }

    fun undoLastStroke() {
      // Find the page with the most recent stroke and remove it
      var latestPage = -1
      var latestStroke: DrawingOverlayView.Stroke? = null
      pageStrokes.forEach { (page, strokes) ->
        if (strokes.isNotEmpty()) {
          val last = strokes.last()
          if (latestStroke == null || last.id > latestStroke!!.id) {
            latestStroke = last; latestPage = page
          }
        }
      }
      if (latestPage < 0) return
      pageStrokes[latestPage]?.removeLast()
      // Update active slot if visible
      val slot = pageToSlot[latestPage]
      slot?.overlay?.setStrokes(pageStrokes[latestPage] ?: mutableListOf())
    }

    // ── private helpers ────────────────────────────────────────────────────

    private fun pageAtY(y: Int): Int? {
      var top = 0
      for (i in heights.indices) {
        val h = (heights[i] * zoom).toInt().coerceAtLeast(1)
        if (y in top..(top + h)) return i
        top += h + gap
      }
      return null
    }

    private fun bind(page: Int) {
      val freeSlot = slots.firstOrNull { it.page < 0 }
      val slot = if (freeSlot != null) {
        freeSlot
      } else if (slots.size < poolSize) {
        val frame = FrameLayout(context)
        val iv = ImageView(context).apply { scaleType = ImageView.ScaleType.FIT_XY }
        val ov = DrawingOverlayView(context)
        frame.addView(iv, FrameLayout.LayoutParams(
          FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT))
        frame.addView(ov, FrameLayout.LayoutParams(
          FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT))
        addView(frame)
        Slot(frame, iv, ov).also { slots.add(it) }
      } else return

      slot.page = page
      slot.imageView.setImageDrawable(null)
      // Restore persisted strokes for this page
      slot.overlay.setStrokes(pageStrokes[page] ?: mutableListOf())
      pageToSlot[page] = slot
    }

    private fun unbind(page: Int) {
      val slot = pageToSlot.remove(page) ?: return
      // Persist strokes before recycling
      pageStrokes[page] = slot.overlay.strokes.toMutableList()
      slot.imageView.setImageDrawable(null)
      slot.page = -1
    }

    private fun pageTop(page: Int): Int {
      var top = 0
      for (i in 0 until page) top += (heights[i] * zoom).toInt().coerceAtLeast(1) + gap
      return top
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
      val total = if (heights.isEmpty()) 1 else
        heights.indices.sumOf { (heights[it] * zoom).toInt().coerceAtLeast(1) + gap } - gap
      setMeasuredDimension(
        resolveSize(contentWidth, widthMeasureSpec),
        resolveSize(total.coerceAtLeast(1), heightMeasureSpec),
      )
      slots.forEach { slot ->
        if (slot.page >= 0) {
          val ph = (heights[slot.page] * zoom).toInt().coerceAtLeast(1)
          slot.frame.measure(
            MeasureSpec.makeMeasureSpec(contentWidth, MeasureSpec.EXACTLY),
            MeasureSpec.makeMeasureSpec(ph, MeasureSpec.EXACTLY),
          )
        }
      }
    }

    override fun onLayout(changed: Boolean, left: Int, top: Int, right: Int, bottom: Int) {
      slots.forEach { slot ->
        if (slot.page >= 0) {
          val y = pageTop(slot.page)
          val ph = (heights[slot.page] * zoom).toInt().coerceAtLeast(1)
          slot.frame.layout(0, y, contentWidth, y + ph)
        }
      }
    }

    override fun onDraw(canvas: Canvas) {
      super.onDraw(canvas)
      heights.indices.forEach { page ->
        val y = pageTop(page)
        val h = (heights[page] * zoom).toInt().coerceAtLeast(1)
        // Drop shadow
        canvas.drawRoundRect(
          4f, (y + 4).toFloat(), (contentWidth + 4).toFloat(), (y + h + 4).toFloat(),
          cornerRadius, cornerRadius, shadowPaint
        )
        // Page background
        canvas.drawRoundRect(
          0f, y.toFloat(), contentWidth.toFloat(), (y + h).toFloat(),
          cornerRadius, cornerRadius, bgPaint
        )
      }
    }
  }

  override fun onDetachedFromWindow() {
    closeDocument()
    executor.shutdown()
    DoculEngine.releaseView()
    super.onDetachedFromWindow()
  }
}

/**
 * Transparent canvas overlay that handles freehand drawing (pen, highlighter, eraser)
 * on top of a PDF page. Strokes are stored as Path objects with their paint settings.
 */
class DrawingOverlayView(context: android.content.Context) : View(context) {
  data class Stroke(
    val id: Long,
    val path: Path,
    val paint: Paint,
  )

  private val _strokes = mutableListOf<Stroke>()
  val strokes: List<Stroke> get() = _strokes

  private var currentPath: Path? = null
  private var currentPaint: Paint? = null
  private var currentTool: String = "pen"
  private var strokeIdCounter = System.currentTimeMillis()
  private var onStrokeEnd: (() -> Unit)? = null

  init { setWillNotDraw(false) }

  fun setStrokes(list: List<Stroke>) {
    _strokes.clear()
    _strokes.addAll(list)
    invalidate()
  }

  /** Returns true if the touch was consumed (drawing active). */
  fun onDrawingTouch(
    event: MotionEvent, x: Float, y: Float,
    tool: String, color: Int, strokeWidth: Float,
    onDone: () -> Unit,
  ): Boolean {
    onStrokeEnd = onDone
    currentTool = tool
    when (event.actionMasked) {
      MotionEvent.ACTION_DOWN -> {
        currentPath = Path().apply { moveTo(x, y) }
        currentPaint = buildPaint(tool, color, strokeWidth)
      }
      MotionEvent.ACTION_MOVE -> {
        currentPath?.lineTo(x, y)
      }
      MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
        val p = currentPath
        val paint = currentPaint
        if (p != null && paint != null) {
          if (tool == "eraser") {
            eraseAt(p)
          } else {
            _strokes.add(Stroke(strokeIdCounter++, p, paint))
          }
          onStrokeEnd?.invoke()
        }
        currentPath = null
        currentPaint = null
      }
    }
    invalidate()
    return true
  }

  private fun buildPaint(tool: String, color: Int, strokeWidth: Float): Paint {
    return Paint(Paint.ANTI_ALIAS_FLAG).apply {
      style = Paint.Style.STROKE
      strokeCap = Paint.Cap.ROUND
      strokeJoin = Paint.Join.ROUND
      when (tool) {
        "highlighter" -> {
          this.color = Color.argb(80,
            Color.red(color), Color.green(color), Color.blue(color))
          this.strokeWidth = strokeWidth * 5f
          xfermode = null
        }
        "eraser" -> {
          this.color = Color.TRANSPARENT
          this.strokeWidth = strokeWidth * 6f
          xfermode = PorterDuffXfermode(PorterDuff.Mode.CLEAR)
        }
        else -> { // pen
          this.color = color
          this.strokeWidth = strokeWidth
          xfermode = null
        }
      }
    }
  }

  private fun eraseAt(eraserPath: Path) {
    // Remove strokes whose bounds intersect the eraser path
    val eraserBounds = android.graphics.RectF()
    eraserPath.computeBounds(eraserBounds, true)
    eraserBounds.inset(-20f, -20f)
    val iter = _strokes.iterator()
    while (iter.hasNext()) {
      val stroke = iter.next()
      val strokeBounds = android.graphics.RectF()
      stroke.path.computeBounds(strokeBounds, true)
      if (android.graphics.RectF.intersects(eraserBounds, strokeBounds)) {
        iter.remove()
      }
    }
  }

  override fun onDraw(canvas: Canvas) {
    super.onDraw(canvas)
    _strokes.forEach { canvas.drawPath(it.path, it.paint) }
    currentPath?.let { currentPaint?.let { paint -> canvas.drawPath(it, paint) } }
  }
}

class DoculThumbnailView(context: android.content.Context, appContext: expo.modules.kotlin.AppContext) :
  ExpoView(context, appContext) {
  override val shouldUseAndroidLayout = true

  private val onLoadComplete by EventDispatcher()
  private val onError by EventDispatcher()

  private val imageView = ImageView(context)
  private val executor: ExecutorService = Executors.newSingleThreadExecutor()
  private val mainHandler = Handler(Looper.getMainLooper())
  private val generation = AtomicLong(0)

  private var sourceMap: Map<String, Any?>? = null
  private var page: Int = 0
  private val activeConnection = AtomicReference<HttpURLConnection?>()
  @Volatile private var downloadCancelled = false

  init {
    DoculEngine.acquireView()
    imageView.scaleType = ImageView.ScaleType.FIT_CENTER
    imageView.setBackgroundColor(Color.WHITE)
    addView(imageView, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT))
  }

  override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
    super.onMeasure(widthMeasureSpec, heightMeasureSpec)
    imageView.measure(widthMeasureSpec, heightMeasureSpec)
  }

  override fun onLayout(changed: Boolean, left: Int, top: Int, right: Int, bottom: Int) {
    super.onLayout(changed, left, top, right, bottom)
    imageView.layout(0, 0, right - left, bottom - top)
  }

  fun setSource(source: Map<String, Any?>) {
    sourceMap = source
    reload()
  }

  fun setPage(page: Int) {
    this.page = page
    reload()
  }

  private fun reload() {
    val source = sourceMap ?: return
    val ticket = generation.incrementAndGet()
    downloadCancelled = false
    imageView.setImageBitmap(null)

    val uri = source["uri"] as? String
    val password = source["password"] as? String
    val data = source["data"] as? String
    val headers = sourceHeaders(source)
    if (uri.isNullOrBlank() && data.isNullOrBlank()) {
      onError(mapOf("code" to 102, "message" to "source URI or data is invalid"))
      return
    }

    DoculEngine.ensureCreated()
    val edge = maxOf(width, height).coerceAtLeast(1)
    executor.execute {
      DoculEngine.acquireOperation()
      try {
        renderThumbnail(ticket, uri, password, data, headers, edge)
      } catch (t: Throwable) {
        if (ticket == generation.get()) {
          postError(ticket, 1, t.message ?: "unknown native error")
        }
      } finally {
        DoculEngine.releaseOperation()
      }
    }
  }

  // Runs on the single-thread executor. Kept out of the Runnable lambda because
  // the executor is not inline, so early `return` statements inside it would be
  // non-local returns and are rejected by the Kotlin compiler.
  private fun renderThumbnail(
    ticket: Long,
    uri: String?,
    password: String?,
    data: String?,
    headers: Map<String, String>,
    edge: Int,
  ) {
    val engine = DoculEngine.handle
    if (engine == 0L) {
      postError(ticket, 100, "docul engine is not initialized")
      return
    }
    val doc = try {
      openDoculDocument(
        context, engine, uri, password, data, headers,
        activeConnection, { downloadCancelled },
      )
    } catch (e: DoculRemoteException) {
      postError(ticket, remoteErrorCode(e), e.message ?: "download failed")
      return
    }
    if (doc == null) {
      postError(ticket, 2, "unsupported source: ${uri ?: "inline data"}")
      return
    }
    if (doc == 0L) {
      postError(ticket, DoculNative.lastErrorCode(), DoculNative.lastErrorMessage())
      return
    }
    try {
      val count = DoculNative.getPageCount(doc)
      if (count < 0) {
        postError(ticket, DoculNative.lastErrorCode(), DoculNative.lastErrorMessage())
        return
      }
      if (page < 0 || page >= count) {
        postError(ticket, 104, "page index out of range")
        return
      }
      val handle = DoculNative.renderThumbnail(doc, page, edge, 1)
      val bitmap = if (handle != 0L) {
        doculBitmapToAndroid(handle).also { DoculNative.destroyBitmap(handle) }
      } else {
        null
      }
      if (bitmap == null) {
        postError(ticket, DoculNative.lastErrorCode(), DoculNative.lastErrorMessage())
        return
      }
      mainHandler.post {
        if (ticket != generation.get()) {
          bitmap.recycle()
          return@post
        }
        imageView.setImageBitmap(bitmap)
        onLoadComplete(mapOf("page" to page))
      }
    } finally {
      DoculNative.closeDocument(doc)
    }
  }

  private fun postError(ticket: Long, code: Int, message: String) {
    mainHandler.post {
      if (ticket == generation.get()) {
        onError(mapOf("code" to code, "message" to message))
      }
    }
  }

  override fun onDetachedFromWindow() {
    generation.incrementAndGet()
    downloadCancelled = true
    activeConnection.get()?.disconnect()
    imageView.setImageBitmap(null)
    executor.shutdown()
    DoculEngine.releaseView()
    super.onDetachedFromWindow()
  }
}
