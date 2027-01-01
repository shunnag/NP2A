// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

#if os(macOS)
import CryptoKit
import Darwin
import Foundation

/// A one-shot boot. Never merge the user's previous machine, media or
/// shared-folder settings into a command-line machine.
public struct RSWindows2000Launch: Sendable {
    public enum Command: Sendable {
        case app, help, version, windows2000(RSWindows2000Launch)
    }

    public enum Failure: LocalizedError, Equatable {
        case syntax(String), absolutePath, unsupported, access, missing, invalidDisk, busy, changed, configuration

        public var errorDescription: String? {
            if Bundle.main.preferredLocalizations.first == "ja" {
                return switch self {
                case .syntax(let option): "引数が正しくないか重複しています（\(option)）。--help で使い方を確認してください。"
                case .absolutePath: "HDIまたはNHDは \"$HOME/Windows 2000.hdi\" のように絶対パスで指定してください。"
                case .unsupported: "このビルドには指定された機器が含まれていません。"
                case .access: "ディスクを読み書きできません。アクセス権を確認するか、--check を外してファイルを選んでください。"
                case .missing: "ディスクが見つかりません。ファイルの場所を確認してください。"
                case .invalidDisk: "有効なHDIまたはNHDを指定してください。拡張子、ヘッダ、ディスク容量を確認してください。"
                case .busy: "ディスクが使用中かロックできません。別のウインドウで使用中の場合は先にWindowsをシャットダウンして閉じてください。"
                case .changed: "起動準備中にディスクが変わりました。ファイルの場所を確認してからやり直してください。"
                case .configuration: "PC-9821の機器構成かIDEディスクを確認できなかったため、起動を中止しました。"
                }
            }
            return switch self {
            case .syntax(let option): "Invalid or repeated argument \(option). See --help."
            case .absolutePath: "Use an absolute path to an HDI or NHD disk, for example \"$HOME/Windows 2000.hdi\". See --help."
            case .unsupported: "This build does not include the requested RS hardware."
            case .access: "Cannot open the disk for reading and writing. Check permissions or launch without --check to select it."
            case .missing: "The disk was not found. Check the file path."
            case .invalidDisk: "Expected a regular .hdi or .nhd file with a complete header and disk data."
            case .busy: "This disk is already in use or cannot be locked. Shut down the other machine first."
            case .changed: "The disk changed while preparing the machine. Check the path and try again."
            case .configuration: "The PC-9821 did not accept the requested hardware or IDE disk. Boot cancelled."
            }
        }
    }

    /// Apply the same explicit overrides to command-line machines and
    /// self-test copies. A request must match what the core can use.
    public struct Resources: Sendable {
        public private(set) var processors: Int?
        private var multiplier: UInt32?
        private var memoryMB: Int?

        public init() {}
        public var isEmpty: Bool { processors == nil && multiplier == nil && memoryMB == nil }

        public mutating func set(_ option: String, to value: String) throws {
            guard let n = UInt32(value), n > 0, String(n) == value else { throw Failure.syntax(option) }
            switch option {
            case "--cpus" where processors == nil && n <= 2: processors = Int(n)
            case "--cpu-multiplier" where multiplier == nil: multiplier = n
            case "--memory-mb" where memoryMB == nil: memoryMB = Int(n)
            default: throw Failure.syntax(option)
            }
        }

        public func applying(to machine: MachineSettings) throws -> MachineSettings {
            var settings = machine
            if let processors {
                // Keep the APIC HAL used by a two-processor installation.
                guard machine.kind == .pc9821, machine[bool: "rs_apic"] else { throw Failure.configuration }
                settings[number: "rs_cpus"] = processors
            }
            if let multiplier {
                settings.multiplier = multiplier
                guard settings.effectiveMultiplier == multiplier else { throw Failure.syntax("--cpu-multiplier") }
            }
            if let memoryMB {
                settings.memoryMB = memoryMB
                guard CoreCatalog(.pc9821).extendedMemoryMB(settings) == memoryMB else { throw Failure.syntax("--memory-mb") }
            }
            return settings
        }
    }

    public enum Display: String, Sendable {
        case xe10, npdisp, off, rsGPU = "rs-gpu"
        var accelerator: RSWindowAccelerator {
            switch self {
            case .xe10: .cirrus
            case .npdisp, .rsGPU: .npdisp
            case .off: .off
            }
        }
    }

    /// Host output only. Leave the guest's mixer, clock, and sound board unchanged.
    public enum AudioBuffer: Int, Sendable, CaseIterable {
        case standard = 50, extended = 80, long = 100

        public init?(argument: String) {
            guard let ms = Int(argument), String(ms) == argument else { return nil }
            self.init(rawValue: ms)
        }

        public var seconds: Double { Double(rawValue) / 1_000 }
    }

    public enum Audio: String, Sendable {
        case board86 = "86", wss, sb16, off
        var board: RSWindows2000.Audio {
            switch self {
            case .board86: .pc9801_86
            case .wss: .mateX
            case .sb16: .soundBlaster16
            case .off: .off
            }
        }
    }

    public enum DiskFormat: String, Sendable, CaseIterable {
        case hdi, nhd

        // NP2kai fdd/sxsihdd.c uses the geometry, not the 32-bit HDI
        // byte count, which can wrap. Read just the fixed header of
        // the selected format, including NHD's exact 15-byte signature.
        fileprivate func accepts(fd: Int32, size: off_t) -> Bool {
            let count = self == .nhd ? 512 : 32
            guard size >= count else { return false }
            var bytes = [UInt8](repeating: 0, count: count)
            return bytes.withUnsafeMutableBytes { buffer in
                guard pread(fd, buffer.baseAddress!, count, 0) == count else { return false }
                func word(_ offset: Int) -> UInt64 {
                    UInt64(UInt16(littleEndian: buffer.loadUnaligned(fromByteOffset: offset, as: UInt16.self)))
                }
                func dword(_ offset: Int) -> UInt64 {
                    UInt64(UInt32(littleEndian: buffer.loadUnaligned(fromByteOffset: offset, as: UInt32.self)))
                }
                let header, cylinders, heads, sectors, bytesPerSector: UInt64
                switch self {
                case .hdi:
                    (header, cylinders, heads, sectors, bytesPerSector) =
                        (dword(8), dword(28), dword(24), dword(20), dword(16))
                case .nhd:
                    guard buffer.starts(with: "T98HDDIMAGE.R0\0".utf8) else { return false }
                    (header, cylinders, heads, sectors, bytesPerSector) =
                        (dword(0x110), dword(0x114), word(0x118), word(0x11a), word(0x11c))
                }
                guard header >= count, [256, 512, 1024].contains(bytesPerSector),
                      (1..<256).contains(sectors), (1..<256).contains(heads),
                      (1..<65536).contains(cylinders) else { return false }
                return header + cylinders * heads * sectors * bytesPerSector <= UInt64(size)
            }
        }
    }

    public let image: URL
    public let format: DiskFormat
    public let display: Display
    public let audio: Audio
    public let audioBuffer: AudioBuffer
    public let pci: Bool
    public let fastStart: Bool
    public let seamless: Bool
    public let mouseWheel: Bool
    public let checkOnly: Bool
    public let settings: MachineSettings

    /// Excludes argv[0]. Preserve Finder and Xcode's single-dash defaults.
    public static func parse(_ arguments: [String]) throws -> Command {
        guard arguments.contains(where: { $0.hasPrefix("--") || $0 == "-h" }) else {
            // A bare filename or misspelled switch must not resume a
            // different machine with its configured disks.
            if let first = arguments.first,
               !first.hasPrefix("-") || arguments.contains(where: { arg in
                   DiskFormat.allCases.contains { arg.lowercased().hasSuffix("." + $0.rawValue) }
               }) {
                throw Failure.syntax("(--windows-2000 required)")
            }
            return .app
        }

        var args = arguments.makeIterator()
        var flags = Set<String>()
        var file: String?
        var display = Display.xe10
        var audio = Audio.board86
        var audioBuffer = AudioBuffer.standard
        var resources = Resources()
        var cards = 0
        while let key = args.next() {
            if key.hasPrefix("-psn_") { continue }
            if ["-NSDocumentRevisionsDebugMode", "-ApplePersistenceIgnoreState",
                "-NSShowNonLocalizedStrings", "-AppleLanguages", "-AppleLocale"].contains(key) {
                guard let value = args.next(), !value.hasPrefix("-") else { throw Failure.syntax(key) }
                continue
            }
            guard flags.insert(key).inserted else { throw Failure.syntax(key) }
            switch key {
            case "--windows-2000", "--display", "--audio", "--audio-buffer-ms", "--voodoo2",
                 "--cpus", "--cpu-multiplier", "--memory-mb":
                guard let value = args.next(), !value.isEmpty, !value.hasPrefix("-"),
                      !value.utf8.contains(0) else { throw Failure.syntax(key) }
                switch key {
                case "--windows-2000": file = value
                case "--cpus", "--cpu-multiplier", "--memory-mb":
                    try resources.set(key, to: value)
                case "--voodoo2":
                    guard let count = Int(value), (0...2).contains(count), String(count) == value else {
                        throw Failure.syntax(key)
                    }
                    cards = count
                case "--display":
                    guard let choice = Display(rawValue: value) else { throw Failure.syntax(key) }
                    display = choice
                case "--audio-buffer-ms":
                    guard let choice = AudioBuffer(argument: value) else { throw Failure.syntax(key) }
                    audioBuffer = choice
                default:
                    guard let choice = Audio(rawValue: value) else { throw Failure.syntax(key) }
                    audio = choice
                }
            case "--help", "-h", "--version", "--pci", "--fast-start", "--no-seamless", "--rsmouse", "--check": break
            default: throw Failure.syntax(key)
            }
        }
        if flags == ["--help"] || flags == ["-h"] { return .help }
        if flags == ["--version"] { return .version }
        if let option = ["--help", "-h", "--version"].first(where: flags.contains) {
            throw Failure.syntax(option)
        }
        guard let file else { throw Failure.syntax("--windows-2000") }
        if flags.contains("--rsmouse") && flags.contains("--no-seamless") {
            throw Failure.syntax("--rsmouse + --no-seamless")
        }
        // App Sandbox may change the working directory to the container.
        // PWD can be inherited from a different directory by a script.
        guard file.hasPrefix("/") else { throw Failure.absolutePath }
        let image = URL(fileURLWithPath: file, isDirectory: false).standardizedFileURL
        guard let format = DiskFormat(rawValue: image.pathExtension.lowercased()) else { throw Failure.invalidDisk }
        let pci = flags.contains("--pci")
        if display == .rsGPU && cards != 0 {
            throw Failure.syntax("--display rs-gpu requires --voodoo2 0")
        }
        if cards != 0 && !pci { throw Failure.syntax("--voodoo2 requires --pci") }
        var selection = RSWindows2000.Selection(restoreDefaults: true)
        selection.display = display.accelerator
        selection.audio = audio.board
        guard let preset = RSWindows2000.freshSettings(pci: pci, selection: selection) else { throw Failure.unsupported }
        var settings = try resources.applying(to: preset)
        if cards > 0 {
            guard CoreCatalog(.pc9821).has("rs_v2") else { throw Failure.unsupported }
            settings[number: "rs_v2"] = cards
        }
        return .windows2000(Self(image: image, format: format, display: display, audio: audio,
                                 audioBuffer: audioBuffer, pci: pci,
                                 fastStart: flags.contains("--fast-start"), seamless: !flags.contains("--no-seamless"),
                                 mouseWheel: flags.contains("--rsmouse"),
                                 checkOnly: flags.contains("--check"), settings: settings))
    }

    /// Keep user-created state slots and file grants separate for each
    /// command-line image. Calculating the path creates no files.
    public var library: EmulatorLibrary {
        let name = SHA256.hash(data: Data(image.path.precomposedStringWithCanonicalMapping.utf8))
            .map { String(format: "%02x", $0) }.joined()
        return EmulatorLibrary(baseDirectory: EmulatorLibrary.standard().baseDirectory
            .appending(path: "Windows 2000", directoryHint: .isDirectory)
            .appending(path: name, directoryHint: .isDirectory))
    }

    public var configuration: EmulatorConfiguration {
        var result = EmulatorConfiguration(baseDirectory: library.baseDirectory)
        result.romDirectory = library.romsDirectory
        result.loadSettings = false
        result.saveSettings = false
        result.rsBackend = .automatic
        result.initialSettings = settings.changes(from: MachineSettings(kind: .pc9821)).map {
            SettingsFile.Entry($0.key, $0.value)
        }
        return result
    }

    /// Core initial settings are deliberately best-effort for normal launches.
    /// For an explicit boot verify the actual machine before the first frame.
    @MainActor
    public func attach(to session: EmulatorSession, holding disk: RSBootDiskLock) async throws {
        guard !checkOnly, disk.image.path == image.path, session.kind == .pc9821,
              session.runState == .paused else { throw Failure.configuration }
        try disk.verifyIdentity()
        try await session.setHardDisk(.ide(0), url: image)
        try await session.reset()
        let valid = try await session.perform { core in
            let expected = settings[number: "rs_cpus"]
            guard let status = core.rsStatus, status.hasAPIC,
                  status.requestedProcessors == expected, status.processors == expected,
                  core.hardDiskPath(.ide(0)) == image.path else { return false }
            let values = Dictionary(uniqueKeysWithValues: CoreCatalog(.pc9821).machineSettingsKeys.compactMap { key in
                core.setting(key).map { (key, $0) }
            })
            let actual = MachineSettings(values: values, kind: .pc9821)
            return actual.values == settings.values
        }
        guard valid else { throw Failure.configuration }
        try disk.verifyIdentity()
    }

    public var summary: String {
        "PC-9821 RS-CPU CPUs=\(settings[number: "rs_cpus"]) APIC=on RAM=\(settings.memoryMB)MB multiplier=\(settings.multiplier) IDE0=\(format.rawValue.uppercased()) PCI=\(pci ? "on" : "off") " +
        "display=\(display.rawValue) audio=\(audio.rawValue) seamless=\(seamless ? "on" : "off") " +
        "rsmouse=\(mouseWheel ? "on" : "off") " +
        "fast-start=\(fastStart ? "on" : "off") audio-buffer-ms=\(audioBuffer.rawValue) voodoo2=\(settings[number: "rs_v2"])"
    }
}

/// Hold the advisory lock for the entire CLI session, including resets.
/// Other emulators and ordinary GUI sessions need not honour this lock.
public final class RSBootDiskLock {
    private let fd: Int32
    private let size: off_t
    public let image: URL

    public init(_ image: URL) throws {
        typealias Failure = RSWindows2000Launch.Failure
        guard image.isFileURL,
              let format = RSWindows2000Launch.DiskFormat(rawValue: image.pathExtension.lowercased()) else {
            throw Failure.invalidDisk
        }
        var pathInfo = stat()
        let found = image.withUnsafeFileSystemRepresentation { path in
            path.map { stat($0, &pathInfo) == 0 } ?? false
        }
        if found && pathInfo.st_mode & S_IFMT != S_IFREG { throw Failure.invalidDisk }
        let handle = image.withUnsafeFileSystemRepresentation { path in
            path.map { open($0, O_RDWR | O_CLOEXEC | O_NONBLOCK) } ?? -1
        }
        guard handle >= 0 else {
            if errno == ENOENT || errno == ENOTDIR { throw Failure.missing }
            if errno == EISDIR { throw Failure.invalidDisk }
            throw Failure.access
        }
        do {
            var info = stat()
            guard fstat(handle, &info) == 0, info.st_mode & S_IFMT == S_IFREG else { throw Failure.invalidDisk }
            guard !found || (info.st_dev == pathInfo.st_dev && info.st_ino == pathInfo.st_ino) else {
                throw Failure.changed
            }
            guard flock(handle, LOCK_EX | LOCK_NB) == 0 else { throw Failure.busy }
            guard format.accepts(fd: handle, size: info.st_size) else { throw Failure.invalidDisk }
            self.size = info.st_size
        } catch {
            close(handle)
            throw error
        }
        self.image = image
        self.fd = handle
    }

    /// The C core opens by name. Check again before allowing its first
    /// instruction, in case the directory entry was replaced meanwhile.
    public func verifyIdentity() throws {
        var held = stat(), current = stat()
        guard fstat(fd, &held) == 0, image.withUnsafeFileSystemRepresentation({ path in
            path.map { stat($0, &current) == 0 } ?? false
        }), current.st_dev == held.st_dev, current.st_ino == held.st_ino, held.st_size == size else {
            throw RSWindows2000Launch.Failure.changed
        }
    }

    deinit { close(fd) }
}
#endif
