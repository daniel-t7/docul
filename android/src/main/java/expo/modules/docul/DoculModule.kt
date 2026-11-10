package expo.modules.docul

import android.graphics.Bitmap
import android.graphics.Color
import android.os.Handler
import android.os.Looper
import android.util.Base64
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import expo.modules.kotlin.modules.Module
import expo.modules.kotlin.modules.ModuleDefinition
import expo.modules.kotlin.viewevent.EventDispatcher
import expo.modules.kotlin.views.ExpoView
import android.net.Uri
import java.net.URI
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicLong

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
      Events("onLoadComplete", "onPageChange", "onError")
      Prop("source") { view: DoculPdfView, source: Map<String, Any?> ->
        view.open(
          uri = source["uri"] as? String,
          password = source["password"] as? String,
          data = source["data"] as? String,
        )
      }
      Prop("maxZoom") { view: DoculPdfView, value: Double? ->
        view.maxZoom = (value ?: 5.0).toFloat()
      }
    }
  }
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

class DoculPdfView(context: android.content.Context, appContext: expo.modules.kotlin.AppContext) :
  ExpoView(context, appContext) {
  private val onLoadComplete by EventDispatcher()
  private val onPageChange by EventDispatcher()
  private val onError by EventDispatcher()

  private val mainHandler = Handler(Looper.getMainLooper())
  private val executor: ExecutorService = Executors.newSingleThreadExecutor()
  private val generation = AtomicLong(0)

  private val scrollView = ScrollView(context)
  private val pagesContainer = LinearLayout(context).apply {
    orientation = LinearLayout.VERTICAL
  }

  private var document: Long = 0
  private var pageCount: Int = 0
  private var pageSizes: Array<FloatArray?> = emptyArray()
  private val pageBitmaps = mutableListOf<Bitmap>()

  var maxZoom: Float = 5f

  init {
    setBackgroundColor(Color.WHITE)
    scrollView.addView(pagesContainer)
    addView(scrollView)
    DoculEngine.acquireView()
  }

  fun open(uri: String?, password: String?, data: String? = null) {
    closeDocument()
    val ticket = generation.get()
    pageCount = 0
    pageSizes = emptyArray()
    pageBitmaps.clear()
    pagesContainer.removeAllViews()

    if (uri.isNullOrBlank() && data.isNullOrBlank()) {
      onError(mapOf("code" to 102, "message" to "source URI or data is invalid"))
      return
    }

    DoculEngine.ensureCreated()
    executor.execute {
      DoculEngine.acquireOperation()
      try {
        openAndRender(ticket, uri, password, data)
      } catch (t: Throwable) {
        if (ticket == generation.get()) {
          postError(ticket, 1, t.message ?: "unknown native error")
        }
      } finally {
        DoculEngine.releaseOperation()
      }
    }
  }

  private fun openAndRender(ticket: Long, uri: String?, password: String?, data: String?) {
    val engine = DoculEngine.handle
    if (engine == 0L) {
      postError(ticket, 100, "docul engine is not initialized")
      return
    }

    val doc = when {
      !data.isNullOrBlank() -> {
        val bytes = Base64.decode(data, Base64.DEFAULT)
        DoculNative.openMemory(engine, bytes, password)
      }
      uri != null && uri.startsWith("content://") -> {
        val bytes = readContentUri(uri)
        if (bytes == null) {
          postError(ticket, 2, "could not read content URI: $uri")
          return
        }
        DoculNative.openMemory(engine, bytes, password)
      }
      else -> {
        val path = resolveLocalPath(uri!!)
        if (path == null) {
          postError(ticket, 2, "unsupported source: $uri")
          return
        }
        DoculNative.openFile(engine, path, password)
      }
    }

    if (doc == 0L) {
      postError(ticket, DoculNative.lastErrorCode(), DoculNative.lastErrorMessage())
      return
    }

    val count = DoculNative.getPageCount(doc)
    if (count < 0) {
      DoculNative.closeDocument(doc)
      postError(ticket, DoculNative.lastErrorCode(), DoculNative.lastErrorMessage())
      return
    }

    val sizes = Array(count) { index -> DoculNative.getPageSize(doc, index) }

    // Render every page at the current view width (Phase 7 bridge validation;
    // lazy/recycled rendering lands in Phase 8).
    val targetWidth = width.takeIf { it > 0 } ?: 1080
    val rendered = ArrayList<Bitmap>(count)
    for (index in 0 until count) {
      if (ticket != generation.get()) {
        DoculNative.closeDocument(doc)
        return
      }
      val size = sizes[index]
      if (size == null || size[0] <= 0f || size[1] <= 0f) continue
      val scale = targetWidth.toFloat() / size[0]
      val targetHeight = (size[1] * scale).toInt().coerceAtLeast(1)
      val bitmapHandle = DoculNative.renderPage(doc, index, targetWidth, targetHeight, 1)
      if (bitmapHandle == 0L) {
        DoculNative.closeDocument(doc)
        postError(ticket, DoculNative.lastErrorCode(), DoculNative.lastErrorMessage())
        return
      }
      val bitmap = bitmapToAndroid(bitmapHandle)
      DoculNative.destroyBitmap(bitmapHandle)
      if (bitmap != null) rendered.add(bitmap)
    }

    mainHandler.post {
      if (ticket != generation.get()) {
        rendered.forEach { it.recycle() }
        DoculNative.closeDocument(doc)
        return@post
      }
      document = doc
      pageCount = count
      pageSizes = sizes
      pageBitmaps.addAll(rendered.map { it })
      rendered.forEachIndexed { index, bitmap ->
        pagesContainer.addView(
          ImageView(context).apply {
            setImageBitmap(bitmap)
            adjustViewBounds = true
          },
          LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT,
            LinearLayout.LayoutParams.WRAP_CONTENT,
          ),
        )
      }
      onLoadComplete(mapOf("numberOfPages" to count))
      onPageChange(mapOf("page" to 0))
    }
  }

  private fun bitmapToAndroid(handle: Long): Bitmap? {
    val info = DoculNative.bitmapInfo(handle) ?: return null
    val width = info[0]
    val height = info[1]
    val stride = info[2]
    val pixels = DoculNative.copyBitmapPixels(handle) ?: return null
    val bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
    if (stride == width * 4) {
      val buffer = java.nio.ByteBuffer.wrap(pixels)
      bitmap.copyPixelsFromBuffer(buffer)
    } else {
      // Strided rows: repack tightly before uploading.
      val packed = ByteArray(width * height * 4)
      for (row in 0 until height) {
        System.arraycopy(
          pixels, row * stride,
          packed, row * width * 4,
          width * 4,
        )
      }
      bitmap.copyPixelsFromBuffer(java.nio.ByteBuffer.wrap(packed))
    }
    return bitmap
  }

  private fun readContentUri(uri: String): ByteArray? {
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
    return when {
      uri.startsWith("file://") -> URI(uri).path
      uri.startsWith("/") -> uri
      else -> null
    }
  }

  private fun postError(ticket: Long, code: Int, message: String) {
    mainHandler.post {
      if (ticket == generation.get()) {
        onError(mapOf("code" to code, "message" to message))
      }
    }
  }

  private fun closeDocument() {
    generation.incrementAndGet()
    if (document != 0L) {
      DoculNative.closeDocument(document)
      document = 0
    }
    pageBitmaps.forEach { it.recycle() }
    pageBitmaps.clear()
  }

  override fun onDetachedFromWindow() {
    closeDocument()
    executor.shutdown()
    DoculEngine.releaseView()
    super.onDetachedFromWindow()
  }
}
