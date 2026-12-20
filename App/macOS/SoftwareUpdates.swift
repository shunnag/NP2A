//
// SoftwareUpdates.swift: the updater in the signed GitHub release.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

#if NP2A_SPARKLE
import Combine
import NP2Kit
import Sparkle
import SwiftUI

/// Start before SwiftUI constructs the menu so its first validation sees a
/// ready updater. Observe both preferences to reflect changes in Sparkle’s UI.
@MainActor
final class SoftwareUpdates: ObservableObject {
    private let display = VersionDisplay()
    private let controller: SPUStandardUpdaterController
    @Published private(set) var canCheck = false
    @Published private(set) var checks = false
    @Published private(set) var downloads = false

    init?() {
        // A locally built machine with fmgen must never be replaced by the
        // standard edition, even if someone changes the packaging flags.
        guard !NP2AApp.version.hasSuffix("f"),
              !EmulatorCore.hasFeature(.fmgen, kind: .pc9821),
              !EmulatorCore.hasFeature(.fmgen, kind: .pc9801) else { return nil }
        controller = SPUStandardUpdaterController(startingUpdater: true, updaterDelegate: nil,
                                                  userDriverDelegate: display)
        let updater = controller.updater
        updater.publisher(for: \.canCheckForUpdates).assign(to: &$canCheck)
        updater.publisher(for: \.automaticallyChecksForUpdates).assign(to: &$checks)
        updater.publisher(for: \.automaticallyDownloadsUpdates).assign(to: &$downloads)
    }

    func check() { controller.updater.checkForUpdates() }

    func setChecks(_ enabled: Bool) { controller.updater.automaticallyChecksForUpdates = enabled }

    func setDownloads(_ enabled: Bool) { controller.updater.automaticallyDownloadsUpdates = enabled }
}

struct CheckForUpdatesButton: View {
    @ObservedObject var updates: SoftwareUpdates

    var body: some View {
        Button("Check for Updates…") { updates.check() }
            .disabled(!updates.canCheck)
    }
}

struct UpdateSettings: View {
    @ObservedObject var updates: SoftwareUpdates

    var body: some View {
        Section("Software Update", scope: .shared) {
            Toggle("Automatically check for updates", isOn: Binding(
                get: { updates.checks }, set: updates.setChecks))
            Toggle("Download updates and install on quit", isOn: Binding(
                get: { updates.checks && updates.downloads }, set: updates.setDownloads))
                .disabled(!updates.checks)
                .settingsHelp(Text("Updates are installed when you quit NP2A. You can keep using the current machine until then."))
        }
    }
}

/// Keep the upstream revision and snapshot date visible in both the
/// update offer and the up-to-date alert. Sparkle compares the build number.
private final class VersionDisplay: NSObject, SPUStandardUserDriverDelegate, SUVersionDisplay {
    func standardUserDriverRequestsVersionDisplayer() -> (any SUVersionDisplay)? { self }

    func formatUpdateVersion(fromUpdate update: SUAppcastItem,
                             andBundleDisplayVersion display: AutoreleasingUnsafeMutablePointer<NSString>,
                             withBundleVersion version: String) -> String {
        display.pointee = NP2AApp.version as NSString
        return update.displayVersionString
    }

    func formatBundleDisplayVersion(_ display: String, withBundleVersion version: String,
                                    matchingUpdate update: SUAppcastItem?) -> String {
        NP2AApp.version
    }
}
#endif
