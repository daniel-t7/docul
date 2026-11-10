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
}
