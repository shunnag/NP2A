//
// StandardSoundFontTests.swift: downloads, integrity and the shared selection.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import CryptoKit
import Foundation
import Synchronization
import Testing
import zlib
@testable import NP2Kit

/// Small, generated banks exercise both kinds of mirror without network
/// access or including an instrument set with the project.
private struct BankFixture: Sendable {
    let bytes = GeneratedSoundFont.data(name: "Standard")
    let folder: URL
    let bank: StandardSoundFont
    let notice: URL

    init() throws {
        folder = try LibraryTests.temporaryDirectory()
        notice = folder.appending(path: "license.txt")
        try Data("test license".utf8).write(to: notice)
        let digest = SHA256.hash(data: bytes).map { String(format: "%02x", $0) }.joined()
        bank = StandardSoundFont(baseDirectory: folder, notice: notice, size: Int64(bytes.count), digest: digest)
    }

    func download(_ content: Data, compressed: Bool = false) throws -> URL {
        let url = folder.appending(path: UUID().uuidString)
        if compressed {
            let file = try #require(gzopen(url.path, "wb"))
            let n = content.withUnsafeBytes { gzwrite(file, $0.baseAddress, UInt32($0.count)) }
            let result = gzclose(file)
            #expect(n == content.count && result == Z_OK)
        } else {
            try content.write(to: url)
        }
        return url
    }

    func install() async throws {
        try await bank.install(progress: { _ in }) { _, _ in try download(bytes, compressed: true) }
    }

    func cleanUp() { try? FileManager.default.removeItem(at: folder) }
}

struct StandardSoundFontTests {
    @Test func destinations() {
        typealias Mirror = StandardSoundFont.Mirror
        #expect(Mirror.allCases == [.soba, .github, .archive])
        #expect(Mirror.soba.url.host() == "soba.dev")
        #expect(Mirror.github.url.path == "/shunnag/NP2A/releases/download/fluidr3-1/FluidR3_GM_GS.sf2.gz")
        #expect(Mirror.github.permits(URL(string: "https://release-assets.githubusercontent.com/asset")))
        #expect(Mirror.archive.permits(URL(string: "https://dn710203.ca.archive.org/file")))
        for mirror in Mirror.allCases {
            #expect(mirror.permits(mirror.url))
            #expect(!mirror.permits(URL(string: "http://soba.dev/file")))
            #expect(!mirror.permits(URL(string: "https://soba.dev.example.org/file")))
            #expect(!mirror.permits(URL(string: "https://examplearchive.org/file")))
            #expect(!mirror.permits(URL(string: "https://github.com:1234/file")))
            #expect(!mirror.permits(URL(string: "file:///tmp/file")))
        }
    }

    @Test func compressedBackupAndAttribution() async throws {
        let test = try BankFixture()
        defer { test.cleanUp() }
        let events = Mutex<[StandardSoundFont.Progress]>([])
        #expect(await !test.bank.isInstalled())
        try await test.bank.install(progress: { event in events.withLock { $0.append(event) } }) { mirror, _ in
            if mirror == .soba { throw URLError(.timedOut) }
            #expect(mirror == .github)
            return try test.download(test.bytes, compressed: true)
        }
        let progress = events.withLock { $0 }
        #expect(progress == [.downloading(.soba, received: 0, total: StandardSoundFont.Mirror.soba.bytes),
                             .downloading(.github, received: 0, total: StandardSoundFont.Mirror.github.bytes), .verifying])
        #expect(await test.bank.isInstalled())
        #expect(try Data(contentsOf: test.bank.url) == test.bytes)
        let notice = test.bank.url.deletingLastPathComponent().appending(path: StandardSoundFont.noticeName)
        #expect(try Data(contentsOf: notice) == Data(contentsOf: test.notice))
        try Data(repeating: 0, count: test.bytes.count).write(to: test.bank.url)
        #expect(await !test.bank.isInstalled())
        try await test.install()
        #expect(await test.bank.isInstalled())
        let target = try test.download(test.bytes)
        try FileManager.default.removeItem(at: test.bank.url)
        try FileManager.default.createSymbolicLink(at: test.bank.url, withDestinationURL: target)
        #expect(await !test.bank.isInstalled())
        await #expect(throws: CocoaError.self) { try await test.install() }
        #expect(try Data(contentsOf: target) == test.bytes)
    }

    @Test func corruptedDownloadAndPrivateReleaseFallBackToRaw() async throws {
        let test = try BankFixture()
        defer { test.cleanUp() }
        let attempts = Mutex<[StandardSoundFont.Mirror]>([])
        try await test.bank.install(progress: { _ in }) { mirror, _ in
            attempts.withLock { $0.append(mirror) }
            switch mirror {
            case .soba: return try test.download(Data(repeating: 1, count: test.bytes.count), compressed: true)
            case .github: throw StandardSoundFont.Failure.unavailable
            case .archive: return try test.download(test.bytes)
            }
        }
        let order = attempts.withLock { $0 }
        #expect(order == [.soba, .github, .archive])
        #expect(await test.bank.isInstalled())
        #expect(try FileManager.default.contentsOfDirectory(atPath: test.folder.path).sorted() == ["SoundFonts", "license.txt"])
    }

    @Test func failuresPreserveInstallation() async throws {
        let test = try BankFixture()
        defer { test.cleanUp() }
        try await test.install()
        await #expect(throws: StandardSoundFont.Failure.invalidFile) {
            try await test.bank.install(progress: { _ in }) { mirror, _ in
                switch mirror {
                case .soba: return try test.download(test.bytes + Data([0]), compressed: true)
                case .github: return try test.download(test.bytes.dropLast())
                case .archive: return try test.download(Data(repeating: 0, count: test.bytes.count))
                }
            }
        }
        await #expect(throws: StandardSoundFont.Failure.unavailable) {
            try await test.bank.install(progress: { _ in }) { _, _ in throw URLError(.timedOut) }
        }
        await #expect(throws: CancellationError.self) {
            try await test.bank.install(progress: { _ in }) { mirror, _ in
                #expect(mirror == .soba)
                throw CancellationError()
            }
        }
        try FileManager.default.removeItem(at: test.notice)
        await #expect(throws: StandardSoundFont.Failure.missingNotice) {
            try await test.bank.install(progress: { _ in }) { _, _ in
                Issue.record("started a download without the license")
                throw URLError(.cancelled)
            }
        }
        #expect(await test.bank.isInstalled())
        let contents = try FileManager.default.contentsOfDirectory(atPath: test.bank.url.deletingLastPathComponent().path)
        #expect(Set(contents) == [StandardSoundFont.fileName, StandardSoundFont.noticeName])
    }

    @Test func cancelledTransferDoesNotInstallOrRetry() async throws {
        let test = try BankFixture()
        defer { test.cleanUp() }
        let task = Task {
            try await test.bank.install(progress: { _ in }) { mirror, _ in
                #expect(mirror == .soba)
                let url = try test.download(test.bytes)
                withUnsafeCurrentTask { $0?.cancel() }
                return url
            }
        }
        await #expect(throws: CancellationError.self) { try await task.value }
        #expect(await !test.bank.isInstalled())
        #expect(try FileManager.default.contentsOfDirectory(atPath: test.folder.path).sorted() == ["SoundFonts", "license.txt"])
    }

    /// Exercise the real public backup over HTTPS only when explicitly requested.
    @Test(.enabled(if: ProcessInfo.processInfo.environment["NP2A_TEST_FLUIDR3_BACKUP"] == "1"))
    func liveSoundFontFallback() async throws {
        let base = try LibraryTests.temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let root = URL(filePath: #filePath).deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let notice = root.appending(path: "Notices/FluidR3_GM_GS.txt")
        let bank = StandardSoundFont(baseDirectory: base, notice: notice, size: StandardSoundFont.size, digest: StandardSoundFont.digest)
        try await bank.install(progress: { _ in }) { mirror, report in
            if mirror == .soba { throw URLError(.timedOut) }
            print("Trying", mirror.rawValue)
            return try await StandardSoundFont.fetch(mirror, progress: report)
        }
        #expect(await bank.isInstalled())
    }
}

extension BootTests.MIDITests {
    @Test(arguments: CoreKind.allCases)
    func standardSoundFontSelection(_ kind: CoreKind) async throws {
        let test = try BankFixture()
        defer { test.cleanUp() }
        let defaults = MemoryPreferenceStore()
        let store = SoundFontStore(defaults: defaults, standard: test.bank)
        await store.prepareForLaunch()
        #expect(store.source == .standard && !store.hasStandard && store.path.isEmpty)
        try await test.install()
        await store.prepareForLaunch()
        #expect(store.hasStandard && store.fileName == StandardSoundFont.fileName)
        #expect(store.fileSize == UInt64(test.bytes.count))
        let session = EmulatorSession()
        var configuration = BootTests.SessionTests.configuration(base: test.folder)
        configuration.soundFont = store.path
        try await session.start(configuration: configuration, kind: kind, audio: nil, paused: true)
        do {
            #expect(try await session.midiStatus().name == "Standard")
            let own = test.folder.appending(path: "My.sf2")
            try GeneratedSoundFont.data(name: "Personal").write(to: own)
            try await session.setSoundFont(own)
            store.adopt(own, accessStarted: false)
            #expect(store.source == .custom)
            let bookmark = try #require(defaults.data(forKey: "NP2A.soundFont.bookmark"))
            try await store.select(.standard, in: session)
            #expect(!store.hasAccess && store.customPath == own.path)
            #expect(defaults.data(forKey: "NP2A.soundFont.bookmark") == bookmark)
            let restored = SoundFontStore(defaults: defaults, standard: test.bank)
            await restored.prepareForLaunch()
            #expect(restored.source == .standard && restored.path == test.bank.url.path)
            try await restored.select(.custom, in: session)
            #expect(session.midi.name == "Personal")
            #expect(try await session.midiStatus().name == "Personal")
            #expect(restored.source == .custom && restored.path == own.path)
            try await restored.select(.standard, in: session)
            #expect(session.midi.name == "Standard")
            try Data("invalid".utf8).write(to: own)
            do {
                try await restored.select(.custom, in: session)
                Issue.record("selected an invalid custom SoundFont")
            } catch is SoundFontError {}
            #expect(try await session.midiStatus().name == "Standard")
            #expect(restored.source == .standard && !restored.hasAccess)
            let changed = Data("a file put here in Finder".utf8)
            try changed.write(to: test.bank.url)
            do {
                try await restored.deleteStandard(in: session)
                Issue.record("deleted an unrelated replacement file")
            } catch is CocoaError {}
            #expect(try Data(contentsOf: test.bank.url) == changed)
            #expect(try await session.midiStatus().name == "Standard")
            try await test.install()
            try changed.write(to: test.bank.installedNotice)
            try await restored.deleteStandard(in: session)
            #expect(try await session.midiStatus().soundFont == .none)
            #expect(try Data(contentsOf: test.bank.installedNotice) == changed)
            #expect(!restored.hasStandard && restored.path.isEmpty && restored.customPath == own.path)
            #expect(try Data(contentsOf: own) == Data("invalid".utf8))
            #expect(await !test.bank.isInstalled())
        } catch {
            await session.stop()
            throw error
        }
        await session.stop()
    }
}
