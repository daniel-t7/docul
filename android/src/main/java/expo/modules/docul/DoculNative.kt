package expo.modules.docul

internal object DoculNative {
  init {
    try {
      System.loadLibrary("docul_jni")
    } catch (_: UnsatisfiedLinkError) {
      // The Expo host may provide the native library through its packaging configuration.
    }
  }

  external fun createEngine(): Long
  external fun destroyEngine(handle: Long)

  external fun openFile(engine: Long, path: String, password: String?): Long
  external fun openMemory(engine: Long, data: ByteArray, password: String?): Long
  external fun closeDocument(document: Long): Int

  external fun getPageCount(document: Long): Int
  external fun getPageSize(document: Long, index: Int): FloatArray?

  external fun renderPage(
    document: Long,
    pageIndex: Int,
    widthPx: Int,
    heightPx: Int,
    format: Int,
  ): Long

  external fun renderPageProgressive(
    document: Long,
    pageIndex: Int,
    widthPx: Int,
    heightPx: Int,
    format: Int,
  ): Long

  external fun renderThumbnail(
    document: Long,
    pageIndex: Int,
    maxEdge: Int,
    format: Int,
  ): Long

  external fun destroyBitmap(bitmap: Long): Int
  external fun bitmapInfo(bitmap: Long): IntArray?
  external fun copyBitmapPixels(bitmap: Long): ByteArray?

  external fun lastErrorCode(): Int
  external fun lastErrorMessage(): String
}
