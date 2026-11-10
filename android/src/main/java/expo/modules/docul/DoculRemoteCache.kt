package expo.modules.docul

import android.content.Context
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.TimeUnit
import java.util.concurrent.locks.ReentrantLock
import java.util.concurrent.atomic.AtomicReference

sealed class DoculRemoteException(message: String) : Exception(message) {
  class Network(message: String) : DoculRemoteException(message)
  class Cancelled : DoculRemoteException("download cancelled")
  class InvalidResponse(val status: Int) :
    DoculRemoteException("invalid response (HTTP $status)")
  class Cache(message: String) : DoculRemoteException(message)
}

// Downloads remote PDFs into the app cache directory. Concurrent requests for
// the same key share one download via a per-key lock; completed downloads are
// served from disk. The cache is bounded by evicting oldest files.
object DoculRemoteCache {
  private const val MAX_BYTES = 100L * 1024 * 1024
  private val locks = ConcurrentHashMap<String, ReentrantLock>()

  // Cache key: URL plus sorted headers, so authenticated variants of the same
  // URL do not collide.
  fun cacheKey(url: String, headers: Map<String, String>): String {
    val material = buildString {
      append(url)
      headers.toSortedMap(String.CASE_INSENSITIVE_ORDER).forEach { (name, value) ->
        append('\n').append(name.lowercase()).append(':').append(value)
      }
    }
    return MessageDigest.getInstance("SHA-256")
      .digest(material.toByteArray(Charsets.UTF_8))
      .joinToString("") { "%02x".format(it) }
  }

  private fun directory(context: Context): File =
    File(context.cacheDir, "docul").apply { mkdirs() }

  private fun cacheFile(context: Context, key: String): File =
    File(directory(context), "$key.pdf")

  // Blocking fetch. Call from a background thread only. The live connection is
  // published through connectionRef so the caller can disconnect() to cancel;
  // isCancelled reports whether the owning view was replaced.
  fun fetch(
    context: Context,
    url: String,
    headers: Map<String, String>,
    connectionRef: AtomicReference<HttpURLConnection?>,
    isCancelled: () -> Boolean,
  ): ByteArray {
    val key = cacheKey(url, headers)
    val file = cacheFile(context, key)
    if (file.isFile && file.length() > 0) return file.readBytes()

    val lock = locks.computeIfAbsent(key) { ReentrantLock() }
    try {
      var locked = false
      while (!locked) {
        locked = lock.tryLock(20, TimeUnit.MILLISECONDS)
        if (!locked && isCancelled()) throw DoculRemoteException.Cancelled()
      }
    } catch (e: InterruptedException) {
      Thread.currentThread().interrupt()
      throw DoculRemoteException.Cancelled()
    }
    try {
      // Another waiter may have populated the cache while we waited.
      if (file.isFile && file.length() > 0) return file.readBytes()

      val connection = (URL(url).openConnection() as HttpURLConnection).apply {
        connectTimeout = 15_000
        readTimeout = 30_000
        instanceFollowRedirects = true
        headers.forEach { (name, value) -> setRequestProperty(name, value) }
      }
      connectionRef.set(connection)
      try {
        val code = connection.responseCode
        if (code !in 200..299) throw DoculRemoteException.InvalidResponse(code)
        val bytes = connection.inputStream.use { input ->
          val output = java.io.ByteArrayOutputStream()
          val chunk = ByteArray(64 * 1024)
          while (true) {
            val read = input.read(chunk)
            if (read < 0) break
            output.write(chunk, 0, read)
          }
          output.toByteArray()
        }
        if (bytes.isEmpty()) throw DoculRemoteException.InvalidResponse(code)
        val tmp = File(file.parentFile, file.name + ".tmp")
        tmp.writeBytes(bytes)
        if (!tmp.renameTo(file)) {
          tmp.delete()
          throw DoculRemoteException.Cache("could not write cache file")
        }
        evictIfNeeded(context)
        return bytes
      } catch (e: DoculRemoteException) {
        throw e
      } catch (e: Exception) {
        if (isCancelled()) throw DoculRemoteException.Cancelled()
        throw DoculRemoteException.Network(e.message ?: "download failed")
      } finally {
        connection.disconnect()
        connectionRef.compareAndSet(connection, null)
      }
    } finally {
      lock.unlock()
      locks.remove(key, lock)
    }
  }

  // Deletes oldest cache files until the directory is under budget.
  private fun evictIfNeeded(context: Context) {
    val files = directory(context).listFiles() ?: return
    var total = 0L
    val entries = files.mapNotNull { file ->
      val size = file.length()
      total += size
      file to size
    }.sortedBy { it.first.lastModified() }
    if (total <= MAX_BYTES) return
    for ((file, size) in entries) {
      if (total <= MAX_BYTES) break
      if (file.delete()) total -= size
    }
  }
}
