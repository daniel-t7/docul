import Foundation
import CryptoKit

enum DoculRemoteError: Error {
  case network(String)
  case cancelled
  case invalidResponse(Int)
  case cache(String)
}

// Cache key for a remote source: URL plus sorted headers, so authenticated
// variants of the same URL do not collide.
private func doculRemoteKey(url: URL, headers: [String: String]) -> String {
  var material = url.absoluteString
  for name in headers.keys.sorted() {
    material += "\n\(name.lowercased()):\(headers[name] ?? "")"
  }
  return SHA256.hash(data: Data(material.utf8))
    .map { String(format: "%02x", $0) }
    .joined()
}

// Box that lets the owning view cancel an in-flight download. `fetch` blocks
// the calling (background) queue on a semaphore; cancelling the task wakes it
// with a cancelled error.
final class DoculDownloadTaskBox {
  private let lock = NSLock()
  private var task: URLSessionTask?
  private var cancelled = false

  func set(_ task: URLSessionTask?) {
    lock.lock()
    self.task = task
    lock.unlock()
  }

  func cancel() {
    lock.lock()
    cancelled = true
    let task = self.task
    lock.unlock()
    task?.cancel()
  }

  var wasCancelled: Bool {
    lock.lock()
    defer { lock.unlock() }
    return cancelled
  }
}

// Downloads remote PDFs into the app caches directory. Concurrent requests for
// the same key share one download via a per-key lock; completed downloads are
// served from disk. The cache is bounded by evicting oldest files.
final class DoculRemoteCache {
  static let shared = DoculRemoteCache()

  private let directory: URL
  private let session: URLSession
  private let maxBytes: Int64 = 100 * 1024 * 1024
  private var locks: [String: NSLock] = [:]
  private let locksGuard = NSLock()

  private init() {
    let caches = FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask).first
      ?? FileManager.default.temporaryDirectory
    directory = caches.appendingPathComponent("docul", isDirectory: true)
    try? FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
    let configuration = URLSessionConfiguration.default
    configuration.timeoutIntervalForRequest = 30
    configuration.timeoutIntervalForResource = 120
    session = URLSession(configuration: configuration)
  }

  private func file(forKey key: String) -> URL {
    directory.appendingPathComponent(key + ".pdf")
  }

  private func lock(forKey key: String) -> NSLock {
    locksGuard.lock()
    defer { locksGuard.unlock() }
    if let existing = locks[key] { return existing }
    let lock = NSLock()
    locks[key] = lock
    return lock
  }

  // Blocking fetch. Call from a background queue only.
  func fetch(url: URL, headers: [String: String],
             taskBox: DoculDownloadTaskBox) throws -> Data {
    let key = doculRemoteKey(url: url, headers: headers)
    let file = file(forKey: key)
    if let data = try? Data(contentsOf: file), !data.isEmpty { return data }

    let lock = lock(forKey: key)
    while !lock.try() {
      if taskBox.wasCancelled { throw DoculRemoteError.cancelled }
      Thread.sleep(forTimeInterval: 0.02)
    }
    defer { lock.unlock() }
    // Another waiter may have populated the cache while we waited.
    if let data = try? Data(contentsOf: file), !data.isEmpty { return data }

    var request = URLRequest(url: url, timeoutInterval: 30)
    request.httpMethod = "GET"
    for (name, value) in headers {
      request.setValue(value, forHTTPHeaderField: name)
    }

    let semaphore = DispatchSemaphore(value: 0)
    var outcome: Result<Data, Error>?
    let task = session.downloadTask(with: request) { location, response, error in
      defer { semaphore.signal() }
      if let error {
        outcome = .failure(error)
        return
      }
      guard let location else {
        outcome = .failure(DoculRemoteError.invalidResponse(0))
        return
      }
      if let http = response as? HTTPURLResponse,
         !(200..<300).contains(http.statusCode) {
        outcome = .failure(DoculRemoteError.invalidResponse(http.statusCode))
        return
      }
      do {
        let data = try Data(contentsOf: location)
        guard !data.isEmpty else {
          throw DoculRemoteError.invalidResponse(0)
        }
        try data.write(to: file, options: .atomic)
        outcome = .success(data)
        self.evictIfNeeded()
      } catch {
        outcome = .failure(error)
      }
    }
    taskBox.set(task)
    if taskBox.wasCancelled { task.cancel() }
    task.resume()
    semaphore.wait()
    taskBox.set(nil)

    guard let outcome else {
      throw DoculRemoteError.network("download did not complete")
    }
    switch outcome {
    case .success(let data):
      return data
    case .failure(let error):
      if taskBox.wasCancelled || (error as? URLError)?.code == .cancelled {
        throw DoculRemoteError.cancelled
      }
      if let remote = error as? DoculRemoteError {
        throw remote
      }
      throw DoculRemoteError.network(error.localizedDescription)
    }
  }

  // Deletes oldest cache files until the directory is under budget.
  private func evictIfNeeded() {
    DispatchQueue.global(qos: .utility).async {
      let manager = FileManager.default
      guard let files = try? manager.contentsOfDirectory(
        at: self.directory,
        includingPropertiesForKeys: [.fileSizeKey, .contentModificationDateKey]
      ) else { return }
      var entries: [(url: URL, size: Int64, date: Date)] = []
      var total: Int64 = 0
      for url in files {
        guard let values = try? url.resourceValues(
          forKeys: [.fileSizeKey, .contentModificationDateKey]
        ), let size = values.fileSize, let date = values.contentModificationDate else {
          continue
        }
        entries.append((url, Int64(size), date))
        total += Int64(size)
      }
      guard total > self.maxBytes else { return }
      for entry in entries.sorted(by: { $0.date < $1.date }) {
        if total <= self.maxBytes { break }
        try? manager.removeItem(at: entry.url)
        total -= entry.size
      }
    }
  }
}
