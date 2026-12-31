// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

import AppKit
import NP2Kit
import UniformTypeIdentifiers

/// Parse before creating an App, so --check, --version, --help and usage
/// errors cannot start the user's ordinary machine (including Resume).
@main
@MainActor
enum RSCommandLine {
    private(set) static var launch: RSWindows2000Launch?
    private static var grant: URL?
    private static var documentLaunch = false

    private static let usage = """
    NP2A-RS [--help | --version]
    NP2A-RS --windows-2000 /absolute/path/DISK [options]
    """

    private static let help = """
    Boot a writable PC-9800 Windows 2000 MPS installation on IDE 0 (HDI or NHD).
    RS-CPU (IA-32), APIC, automatic backend. Defaults to two CPUs, 64 MB and 2.4576 MHz x 32.
    Ordinary settings, mounted disks, shared folders and Resume are not loaded.

      --cpus 1|2                  Set the CPU count for this boot. Both choices keep APIC enabled.
      --cpu-multiplier N          Multiply 2.4576 MHz by N. Higher values can slow down playback.
      --memory-mb N               Extended RAM in MB
      --display xe10|rs-gpu|npdisp|off
                                  Display adapter (default xe10). RS-GPU uses NPDISP without Voodoo2.
      --audio 86|wss|sb16|off     Sound board (default PC-9801-86)
      --audio-buffer-ms 50|80|100 Mac audio queue target (default 50 ms).
                                  Higher values tolerate stalls but delay sound.
      --pci                       Enable PCI only for a PCI installation
      --voodoo2 0|1|2             12 MB Voodoo2 boards (2 for SLI, requires --pci)
      --no-seamless               Disable NT seamless mouse integration
      --rsmouse                   Send wheel events to an installed RSMOUSE driver
      --fast-start                Run muted and unpaced until the first key or click
      --check                     Check the disk, access and lock without booting

    Match the installed HAL, bus and drivers. This does not install Windows.
    On first use macOS may ask you to select the requested disk. --check never
    prompts and cannot verify the guest OS. Windows writes to the specified disk.
    Only --windows-2000 sessions share this lock. Never open the same disk in
    another emulator or in a regular NP2A-RS window while it is in use.
    Use a powered-off copy. Shut down Windows before quitting or reusing the disk.

    """
    private static let japaneseHelp = """
    PC-9800 MPS用のWindows 2000をIDEの1台目（HDIまたはNHD）から起動します。
    RS-CPU (IA-32)、APIC、実行方式は自動。標準は2 CPU、64 MB、2.4576 MHz × 32です。
    普段の設定、接続中のディスク、共有フォルダ、再開状態は読み込みません。

      --cpus 1|2                  この起動で使うCPU数。1 CPUでもAPICは有効です
      --cpu-multiplier N          2.4576 MHzの倍率。高い値では実時間より遅くなる場合があります
      --memory-mb N               拡張メモリの容量（MB）
      --display xe10|rs-gpu|npdisp|off
                                  画面（標準はCirrus · Xe10）。rs-gpu は Voodoo2 なしの NPDISP を使用
      --audio 86|wss|sb16|off     音源（標準はPC-9801-86、offで音源なし）
      --audio-buffer-ms 50|80|100 Macの音声バッファの目標値（標準50 ms）
                                  大きくすると一時的な遅れに強くなり、音が出るのが遅くなります。
      --pci                       PCIありでインストールした場合に指定
      --voodoo2 0|1|2             Voodoo2 12 MBの枚数（2枚でSLI、搭載時は --pci 必須）
      --no-seamless               NT用シームレスマウスを使わない
      --rsmouse                   導入済みの RSMOUSE にホイール入力を送る
      --fast-start                最初のキーかクリックまで無音で早送り
      --check                     起動せずにディスクの形式、権限、ロックを確認

    インストール時のHAL、バス、ドライバに合わせます。OSのインストール機能はありません。
    macOSが許可を求めたら指定のディスクを選びます。--check は選択画面を出さず、OSの内容は調べません。
    ロックは --windows-2000 で起動したアプリ間だけで有効です。通常起動や他のアプリとの同時使用は避けてください。
    Windowsは指定のディスクに書き込みます。停止中のコピーを使い、終了前にWindowsをシャットダウンしてください。

    """

    static func main() {
        let args = Array(CommandLine.arguments.dropFirst())
        if SelfTest.isRequested && args.contains("--windows-2000") {
            fail(RSWindows2000Launch.Failure.syntax("--selftest"))
        }
        guard !SelfTest.isRequested, !AppDelegate.isPreviewHost else {
            NP2AApp.main()
            return
        }
        do {
            switch try RSWindows2000Launch.parse(args) {
            case .app: break
            case .help:
                print(usage)
                print()
                print(Bundle.main.preferredLocalizations.first == "ja" ? japaneseHelp : help)
                print("""
                app="/Applications/NP2A-RS.app"
                disk="$HOME/Windows 2000.hdi"
                open -n -a "$app" "$disk" --args --windows-2000 "$disk" --fast-start
                """)
                return
            case .version: print("NP2A-RS \(NP2AApp.version)"); return
            case .windows2000(let plan):
                if plan.checkOnly {
                    defer { endAccess() }
                    let disk = try openDisk(plan)
                    try disk.verifyIdentity()
                    print("\(plan.format.rawValue.uppercased()) OK \(plan.summary)")
                    return
                }
                launch = plan
            }
        } catch {
            fail(error)
        }
        NP2AApp.main()
    }

    private static func fail(_ error: Error, message: String? = nil) -> Never {
        FileHandle.standardError.write(Data("NP2A-RS: \(message ?? error.localizedDescription)\n".utf8))
        switch error as? RSWindows2000Launch.Failure {
        case .syntax, .absolutePath: exit(EX_USAGE)
        case .missing: exit(EX_NOINPUT)
        case .access: exit(EX_NOPERM)
        case .busy: exit(EX_TEMPFAIL)
        case .invalidDisk: exit(EX_DATAERR)
        default: exit(EX_CONFIG)
        }
    }

    /// Launch Services supplies a document event for sandbox access. Its
    /// initial files must never replace IDE 0 or attach an extra disk.
    static func documents(_ urls: [URL], running: Bool) -> [URL] {
        guard let launch else { return urls }
        if !running && !urls.isEmpty {
            documentLaunch = true
            return []
        }
        return urls.filter { $0.standardizedFileURL.path != launch.image.path }
    }

    /// 'open' has no terminal to report a disk error to. Reuse the app's
    /// startup error view. Direct invocations still exit with a status.
    private static func startupFailure(_ error: Error, model: AppModel) async {
        guard documentLaunch else { fail(error, message: model.startupError) }
        await model.shutdown()
        endAccess()
        let message = model.startupError ?? error.localizedDescription
        model.startupError = message
        FileHandle.standardError.write(Data("NP2A-RS: \(message)\n".utf8))
    }

    /// This grant belongs to one CLI image only. Never follow a bookmark
    /// to a moved disk when the command still names the original path.
    private static func openDisk(_ plan: RSWindows2000Launch) throws -> RSBootDiskLock {
        let file = plan.library.baseDirectory.appending(path: "Disk.bookmark")
        if let data = try? Data(contentsOf: file) {
            var stale = false
            if let url = try? URL(resolvingBookmarkData: data, options: [.withSecurityScope, .withoutUI],
                                  relativeTo: nil, bookmarkDataIsStale: &stale),
               url.standardizedFileURL.path == plan.image.path, url.startAccessingSecurityScopedResource() {
                grant = url
            }
        }
        return try RSBootDiskLock(plan.image)
    }

    private static func authorize(_ plan: RSWindows2000Launch) async throws -> RSBootDiskLock {
        let panel = NSOpenPanel()
        panel.directoryURL = plan.image.deletingLastPathComponent()
        panel.allowedContentTypes = [UTType(filenameExtension: plan.format.rawValue) ?? .data]
        panel.message = String(localized: "Select “\(plan.image.lastPathComponent)” to allow Windows to read and write this disk. Access is remembered for this command.")
        let result = await panel.begin()
        guard result == .OK, let url = panel.url else { exit(EX_NOPERM) }
        guard url.standardizedFileURL.path == plan.image.path else { throw RSWindows2000Launch.Failure.changed }
        if url.startAccessingSecurityScopedResource() { grant = url }
        let disk = try RSBootDiskLock(plan.image)
        try plan.library.prepare()
        let file = plan.library.baseDirectory.appending(path: "Disk.bookmark")
        try BookmarkStore.makeBookmark(for: url).write(to: file, options: .atomic)
        return disk
    }

    static func start(_ model: AppModel) async {
        guard let launch else {
            await model.start()
            return
        }
        do {
            let disk: RSBootDiskLock
            do {
                disk = try openDisk(launch)
            } catch RSWindows2000Launch.Failure.access {
                endAccess()
                disk = try await authorize(launch)
            }
            await model.start(holding: disk)
            guard model.session.isRunning else {
                await startupFailure(RSWindows2000Launch.Failure.configuration, model: model)
                return
            }
            FileHandle.standardError.write(Data("NP2A-RS: started \(launch.summary)\n".utf8))
        } catch {
            await startupFailure(error, model: model)
        }
    }

    static func endAccess() {
        grant?.stopAccessingSecurityScopedResource()
        grant = nil
    }
}
