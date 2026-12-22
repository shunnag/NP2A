//
// NP2AApp.swift: the macOS app.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI

struct NP2AApp: App {
    /// Includes the NP2kai snapshot, NP2A build and optional fmgen suffix.
    static let version = Bundle.main.object(forInfoDictionaryKey: "NP2AVersion") as? String ?? "?"

    @NSApplicationDelegateAdaptor(AppDelegate.self) private var delegate

    var body: some Scene {
        Window("NP2A-RS", id: SceneID.main) {
            MainWindowView(model: delegate.model)
        }
        // Actual Size with the toolbar and the status bar; MainWindowView
        // sizes the window once it is shown (Double Size where it fits).
        .defaultSize(width: 640, height: 476)
        .windowToolbarStyle(.unified)
        .defaultLaunchBehavior(SelfTest.isRequested ? .suppressed : .presented)
        .restorationBehavior(SelfTest.isRequested || delegate.model.windowsLaunch != nil ? .disabled : .automatic)
        .commands {
            AppCommands(model: delegate.model)
        }

        Window("NP2A-RS Help", id: SceneID.help) {
            QuickStartView(model: delegate.model)
        }
        .defaultSize(width: 560, height: 580)
        .windowResizability(.contentMinSize)
        .defaultLaunchBehavior(.suppressed)
        .restorationBehavior(.disabled)
        .commandsRemoved()

        Window("Acknowledgements", id: SceneID.acknowledgements) {
            AcknowledgementsView()
        }
        .defaultSize(width: 720, height: 640)
        .windowResizability(.contentMinSize)
        .defaultLaunchBehavior(.suppressed)
        .restorationBehavior(.disabled)
        // Opened from Help > Acknowledgements only, not the Window menu.
        .commandsRemoved()

        Settings {
            SettingsView(model: delegate.model)
        }
    }
}

enum SceneID {
    static let main = "main"
    static let help = "help"
    static let acknowledgements = "acknowledgements"
}

/// Opens files from Finder, quits with the main window and shuts the core
/// down cleanly; runs the self-test when asked to.
final class AppDelegate: NSObject, NSApplicationDelegate {
    /// The self-test and the preview host keep the person's preferences and
    /// library out of it.
    @MainActor let model = AppModel(preview: AppDelegate.isPreviewHost || SelfTest.isRequested,
                                    windows: RSCommandLine.launch)
    @MainActor private var terminating = false

    /// The process hosts Xcode previews.
    nonisolated static var isPreviewHost: Bool {
        ProcessInfo.processInfo.environment["XCODE_RUNNING_FOR_PREVIEWS"] == "1"
    }

    @MainActor
    func applicationWillFinishLaunching(_ notification: Notification) {
        if SelfTest.isRequested {
            NSApp.setActivationPolicy(.prohibited)
        }
    }

    @MainActor
    func applicationDidFinishLaunching(_ notification: Notification) {
        MenuAccessibilityHelp.start()
        if SelfTest.isRequested {
            SelfTest.appModel = model
            SelfTest.run()
            return
        }
        // Xcode runs the app to host its previews: the machine must not start
        // there, as it would open the configured disks and images.
        guard !Self.isPreviewHost else { return }
        #if DEBUG
        // Debug builds only: -NP2ADockIcon Neko98-RA2 (or Neko98-DAU2) shows
        // that icon on the Dock tile while the app runs, whatever the
        // machine type, to try the run-time icons.
        if let name = UserDefaults.standard.string(forKey: "NP2ADockIcon"), let icon = AppIcon(rawValue: name) {
            DockIcon.shared.show(icon)
            DockIcon.shared.isPinned = true
        }
        #endif
        Task { await RSCommandLine.start(model) }
    }

    @MainActor
    func application(_ application: NSApplication, open urls: [URL]) {
        guard !SelfTest.isRequested, !Self.isPreviewHost else { return }
        // Launch Services may deliver the boot HDI to grant sandbox access.
        // It is already reserved for IDE 0, never mount it a second time.
        let urls = urls.filter { $0.standardizedFileURL.path != model.windowsLaunch?.image.path }
        guard !urls.isEmpty else { return }
        Task {
            // Files opened at launch wait for the core.
            while (!model.session.isRunning || !model.machineTypeControlsEnabled) && model.startupError == nil {
                try? await Task.sleep(for: .milliseconds(50))
            }
            guard model.session.isRunning else { return }
            model.open(urls)
        }
    }

    @MainActor
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
        // Launch Services can close a transient window while a hidden
        // main window is still running (open -j). Keep its HDI alive.
        if model.windowsLaunch != nil, sender.isHidden, let main = model.mainWindow,
           sender.windows.contains(where: { $0 === main }) { return false }
        return !SelfTest.isRequested
    }

    @MainActor
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        guard !SelfTest.isRequested, model.session.isRunning, !terminating else { return .terminateNow }
        terminating = true
        Task {
            await model.shutdown()
            RSCommandLine.endAccess()
            NSApp.reply(toApplicationShouldTerminate: true)
        }
        return .terminateLater
    }

    @MainActor
    func applicationSupportsSecureRestorableState(_ app: NSApplication) -> Bool { true }
}
