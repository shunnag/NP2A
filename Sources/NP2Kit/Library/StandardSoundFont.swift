//
// StandardSoundFont.swift: verified, on-demand FluidR3 installation.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import CryptoKit
import Foundation
import Synchronization
import zlib

/// The optional bank is shared by both machines. Only the uncompressed
/// bytes identified by Musical Artifacts 1229 may become the installed file.
public struct StandardSoundFont: Sendable {
    public static let fileName = "FluidR3_GM_GS.sf2"
    public static let noticeName = "FluidR3_GM_GS.txt"
    public static let size: Int64 = 151_001_312
    static let digest = "545b2833936f15f04df5f0c5c4096b3ba6ced46ec7031f61991cae46f8681986"

    public enum Mirror: String, CaseIterable, Sendable {
        case soba, github, archive

        public var url: URL {
            switch self {
            case .soba: URL(string: "https://soba.dev/assets/soundfonts/FluidR3_GM_GS.sf2.gz?v=545b2833936f")!
            case .github: URL(string: "https://github.com/shunnag/NP2A/releases/download/fluidr3-1/FluidR3_GM_GS.sf2.gz")!
            case .archive: URL(string: "https://archive.org/download/fluidr3-gm-gs/FluidR3_GM_GS.sf2")!
            }
        }

        /// The first two hosts carry the gzip file with its license. The
        /// original mirror carries the same SF2 directly.
        public var bytes: Int64 { self == .archive ? StandardSoundFont.size : 134_016_073 }

        func permits(_ destination: URL?) -> Bool {
            guard let destination, destination.scheme == "https", let host = destination.host()?.lowercased(),
                  destination.user == nil, destination.password == nil,
                  destination.port == nil || destination.port == 443 else { return false }
            if host == url.host() { return true }
            switch self {
            case .soba: return false
            case .github: return host == "release-assets.githubusercontent.com" || host == "objects.githubusercontent.com"
            case .archive: return host.hasSuffix(".archive.org")
            }
        }
    }

    public enum Progress: Equatable, Sendable {
        case downloading(Mirror, received: Int64, total: Int64)
        case verifying
    }

    public enum Failure: Error, Sendable {
        case unavailable, invalidFile, missingNotice
    }

    public let url: URL
    public let notice: URL?
    let expectedSize: Int64
    private let expectedDigest: String

    public init(baseDirectory: URL) {
        self.init(baseDirectory: baseDirectory,
                  notice: Bundle.main.url(forResource: Self.noticeName, withExtension: nil, subdirectory: "Notices"),
                  size: Self.size, digest: Self.digest)
    }

    init(baseDirectory: URL, notice: URL?, size: Int64, digest: String) {
        url = baseDirectory.appending(path: "SoundFonts", directoryHint: .isDirectory).appending(path: Self.fileName)
        self.notice = notice
        expectedSize = size
        expectedDigest = digest
    }

    /// A URL can cache resource values across a replacement in Finder.
    /// Inspect the current entry without following a symbolic link.
    private static func entry(_ location: URL, type: mode_t) -> stat? {
        var info = stat()
        guard lstat(location.path(percentEncoded: false), &info) == 0, info.st_mode & S_IFMT == type else { return nil }
        return info
    }

    /// Never start a network request during launch or a machine switch.
    /// Check the local file off the main actor before handing it to the synth.
    @concurrent public func isInstalled() async -> Bool {
        guard Self.entry(url.deletingLastPathComponent(), type: S_IFDIR) != nil,
              let file = Self.entry(url, type: S_IFREG), file.st_size == expectedSize else { return false }
        #if os(macOS)
        guard file.st_flags & UInt32(SF_DATALESS) == 0 else { return false }
        #endif
        do {
            try verify(url, writingTo: nil)
            return true
        } catch {
            return false
        }
    }

    var installedNotice: URL { url.deletingLastPathComponent().appending(path: Self.noticeName) }

    public typealias Report = @Sendable (Progress) -> Void
    typealias Fetch = @Sendable (Mirror, @escaping Report) async throws -> URL

    /// The app never needs GitHub credentials. If a mirror is unavailable,
    /// including a private release or a bad response, try the next one.
    public func install(progress: @escaping Report) async throws {
        try await install(progress: progress, fetch: Self.fetch)
    }

    @concurrent func install(progress: @escaping Report, fetch: Fetch) async throws {
        try Task.checkCancellation()
        guard let notice, let credit = try? Data(contentsOf: notice), !credit.isEmpty else { throw Failure.missingNotice }
        let folder = url.deletingLastPathComponent()
        let fm = FileManager.default
        try fm.createDirectory(at: folder, withIntermediateDirectories: true)
        guard Self.entry(folder, type: S_IFDIR) != nil else {
            throw CocoaError(.fileWriteNoPermission)
        }
        var failure = Failure.unavailable
        for mirror in Mirror.allCases {
            try Task.checkCancellation()
            progress(.downloading(mirror, received: 0, total: mirror.bytes))
            let download: URL
            do {
                download = try await fetch(mirror, progress)
            } catch {
                try Task.checkCancellation()
                if error is CancellationError { throw error }
                if error is CocoaError { throw error }
                if case Failure.invalidFile = error { failure = .invalidFile }
                if let code = (error as? URLError)?.code,
                   [.cannotCreateFile, .cannotWriteToFile, .cannotCloseFile, .notConnectedToInternet].contains(code) {
                    throw error
                }
                continue
            }
            defer { try? fm.removeItem(at: download) }
            try Task.checkCancellation()
            progress(.verifying)
            let staging = folder.appending(path: ".\(Self.fileName).\(UUID().uuidString)")
            defer { try? fm.removeItem(at: staging) }
            do {
                try verify(download, writingTo: staging)
            } catch Failure.invalidFile {
                failure = .invalidFile
                continue
            }
            try Task.checkCancellation()
            let replacing = fm.fileExists(atPath: url.path)
            if replacing && Self.entry(url, type: S_IFREG) == nil {
                throw CocoaError(.fileWriteFileExists)
            }
            try credit.write(to: installedNotice, options: .atomic)
            if replacing {
                _ = try fm.replaceItemAt(url, withItemAt: staging, options: .usingNewMetadataOnly)
            } else {
                try fm.moveItem(at: staging, to: url)
            }
            return
        }
        throw failure
    }

    /// zlib reads either gzip or a plain file. Bound the output before
    /// writing any block and hash that exact stream. No archive paths
    /// are extracted and no full-size copy is kept in memory.
    private func verify(_ source: URL, writingTo staging: URL?) throws {
        guard let input = gzopen(source.path(percentEncoded: false), "rb") else { throw CocoaError(.fileReadUnknown) }
        defer { gzclose(input) }
        let output: FileHandle?
        if let staging {
            try Data().write(to: staging, options: .withoutOverwriting)
            output = try FileHandle(forWritingTo: staging)
        } else {
            output = nil
        }
        defer { try? output?.close() }
        var hash = SHA256()
        var size: Int64 = 0
        var buffer = Data(count: 256 * 1024)
        while true {
            try Task.checkCancellation()
            let n = buffer.withUnsafeMutableBytes { gzread(input, $0.baseAddress, UInt32($0.count)) }
            if n == 0 { break }
            guard n > 0, size + Int64(n) <= expectedSize else { throw Failure.invalidFile }
            size += Int64(n)
            let chunk = buffer.prefix(Int(n))
            hash.update(data: chunk)
            try output?.write(contentsOf: chunk)
        }
        var error: Int32 = 0
        gzerror(input, &error)
        guard error == Z_OK, size == expectedSize,
              hash.finalize().map({ String(format: "%02x", $0) }).joined() == expectedDigest else {
            throw Failure.invalidFile
        }
        try output?.synchronize()
    }

    static func fetch(_ mirror: Mirror, progress: @escaping Report) async throws -> URL {
        let config = URLSessionConfiguration.ephemeral
        config.timeoutIntervalForRequest = 25
        config.timeoutIntervalForResource = 900
        config.httpCookieStorage = nil
        config.urlCredentialStorage = nil
        config.urlCache = nil
        let monitor = DownloadMonitor(mirror: mirror, progress: progress)
        let session = URLSession(configuration: config, delegate: monitor, delegateQueue: nil)
        defer { session.finishTasksAndInvalidate() }
        var request = URLRequest(url: mirror.url)
        request.setValue("identity", forHTTPHeaderField: "Accept-Encoding")
        let task = session.downloadTask(with: request)
        return try await withTaskCancellationHandler {
            try await withCheckedThrowingContinuation { continuation in
                monitor.completion.withLock { $0 = continuation }
                if Task.isCancelled {
                    monitor.finish(.failure(CancellationError()))
                } else {
                    task.resume()
                }
            }
        } onCancel: {
            task.cancel()
        }
    }

    // A delegate-based task provides incremental progress on macOS.
    private final class DownloadMonitor: NSObject, URLSessionDownloadDelegate {
        let mirror: Mirror
        let progress: Report
        let completion = Mutex<CheckedContinuation<URL, any Error>?>(nil)

        func finish(_ result: Result<URL, any Error>) {
            let continuation = completion.withLock { stored in
                defer { stored = nil }
                return stored
            }
            continuation?.resume(with: result)
        }

        init(mirror: Mirror, progress: @escaping Report) {
            self.mirror = mirror
            self.progress = progress
        }

        func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                        newRequest request: URLRequest, completionHandler: @escaping @Sendable (URLRequest?) -> Void) {
            completionHandler(mirror.permits(request.url) ? request : nil)
        }

        func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didWriteData bytesWritten: Int64,
                        totalBytesWritten received: Int64, totalBytesExpectedToWrite expected: Int64) {
            guard received <= mirror.bytes, expected <= mirror.bytes else {
                downloadTask.cancel()
                return
            }
            if received == mirror.bytes || received / 262_144 != (received - bytesWritten) / 262_144 {
                progress(.downloading(mirror, received: received, total: mirror.bytes))
            }
        }

        func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didFinishDownloadingTo location: URL) {
            guard let response = downloadTask.response as? HTTPURLResponse, response.statusCode == 200,
                  mirror.permits(response.url) else {
                finish(.failure(Failure.unavailable))
                return
            }
            guard let size = try? location.resourceValues(forKeys: [.fileSizeKey]).fileSize, size == mirror.bytes else {
                finish(.failure(Failure.invalidFile))
                return
            }
            // URLSession removes location as soon as this method returns.
            let file = FileManager.default.temporaryDirectory.appending(path: "FluidR3-\(UUID().uuidString)")
            finish(Result {
                try FileManager.default.moveItem(at: location, to: file)
                return file
            })
        }

        func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: (any Error)?) {
            if let error { finish(.failure(error)) }
        }
    }
}
