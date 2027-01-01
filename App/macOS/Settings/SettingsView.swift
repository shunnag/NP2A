//
// SettingsView.swift: the Settings window, and what its panes share.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI

/// Lets menu commands pick the pane the Settings window shows.
@MainActor
@Observable
final class SettingsRouter {
    static let shared = SettingsRouter()
    var selection: SettingsPane = .general
    /// The Advanced pane's search text (kept while the window is closed;
    /// the self-test sets it).
    var advancedSearch = ""
}

/// The panes gather NP2kai for Windows' Configure, Screen option, Sound
/// option, MIDI option, Serial option, PCI and Calendar dialogs and the
/// switches of its Device and Other menus; the Advanced pane holds the
/// settings Windows keeps in np2kai.ini only.
struct SettingsView: View {
    let model: AppModel
    @State private var router = SettingsRouter.shared

    var body: some View {
        let editor = model.settingsEditor
        TabView(selection: $router.selection) {
            Tab("General", systemImage: "gearshape", value: SettingsPane.general) {
                GeneralPane(model: model, editor: editor)
                    .settingsPane(.general)
            }
            Tab("Machine", systemImage: "cpu", value: SettingsPane.machine) {
                MachinePane(model: model, editor: editor)
                    .settingsPane(.machine)
            }
            Tab("Display", systemImage: "display", value: SettingsPane.display) {
                DisplayPane(model: model, editor: editor)
                    .settingsPane(.display)
            }
            Tab("Sound", systemImage: "speaker.wave.2", value: SettingsPane.sound) {
                SoundPane(model: model, editor: editor)
                    .settingsPane(.sound)
            }
            Tab("Drives", systemImage: "internaldrive", value: SettingsPane.drives) {
                DrivesPane(model: model, editor: editor)
                    .settingsPane(.drives)
            }
            Tab("Input", systemImage: "keyboard", value: SettingsPane.input) {
                InputPane(model: model, editor: editor)
                    .settingsPane(.input)
            }
            Tab("Devices", systemImage: "cable.connector", value: SettingsPane.devices) {
                DevicesPane(model: model, editor: editor)
                    .settingsPane(.devices)
            }
            Tab("Advanced", systemImage: "gearshape.2", value: SettingsPane.advanced) {
                AdvancedPane(model: model, editor: editor)
                    .settingsPane(.advanced)
            }
        }
        // Discard a previous machine's open sheets, confirmations and
        // partially typed values. Keep the selected tab and search text.
        .id(editor.kind)
        .disabled(model.isSwitchingMachineType)
        .scenePadding()
        .frame(width: 680)
        .background(SettingsWindowObserver())
        // The guest changes some settings (the DIP and memory switches, the
        // calendar offset), and the menus others: read them again whenever
        // the window opens.
        .task {
            if await model.commitSettings() { await model.reloadSettings() }
        }
        .onChange(of: editor.settings) { _, _ in
            Task { await model.commitSettings() }
        }
    }
}

extension SettingsPane {
    /// The pane's name, as on its tab.
    var title: String {
        switch self {
        case .general: String(localized: "General")
        case .machine: String(localized: "Machine")
        case .display: String(localized: "Display")
        case .sound: String(localized: "Sound")
        case .drives: String(localized: "Drives")
        case .input: String(localized: "Input")
        case .devices: String(localized: "Devices")
        case .advanced: String(localized: "Advanced")
        }
    }
}

/// "Takes effect after a reset" with a Reset Now button, which asks as
/// Machine > Reset… does (when General > Ask before resetting is on), on
/// the Settings window.
struct ResetNotice: View {
    let model: AppModel
    var message: LocalizedStringKey = "Changes take effect when the machine is reset."
    @State private var confirmReset = false

    var body: some View {
        HStack {
            Image(systemName: "arrow.counterclockwise.circle")
                .foregroundStyle(.secondary)
                .accessibilityHidden(true)
            Text(message)
                .font(.callout)
                .foregroundStyle(.secondary)
            Spacer()
            Button("Reset Now") {
                if model.preferences.confirmReset {
                    confirmReset = true
                } else {
                    model.reset()
                }
            }
            .disabled(!model.resetPending || !model.session.isRunning)
        }
        .modifier(ResetConfirmation(isPresented: $confirmReset, model: model))
    }
}

/// The confirmation of Machine > Reset…, on the window of the view it is
/// attached to. The person chose to reset, so, as for Empty Trash in the
/// HIG (Alerts > Buttons), Reset is the default button (Return) without
/// the destructive style; Esc and Command-period cancel.
struct ResetConfirmation: ViewModifier {
    @Binding var isPresented: Bool
    let model: AppModel

    func body(content: Content) -> some View {
        content
            .confirmationDialog("Reset the machine?", isPresented: $isPresented) {
                Button("Reset") { model.reset() }
                    .keyboardShortcut(.defaultAction)
                Button("Cancel", role: .cancel) {}
            } message: {
                Text("Unsaved work in the emulated machine will be lost.")
            }
    }
}

/// The bar under a pane's settings, which stays in place while they scroll:
/// the reset notice for panes with settings that take effect at a reset, and
/// Restore Defaults for the settings of the pane (SettingsPane.coreKeys and
/// preferenceKeys; never disk images, bookmarks, recent items or the ROM
/// folder).
struct SettingsPaneFooter: View {
    let pane: SettingsPane
    let model: AppModel
    let editor: MachineSettingsEditor
    var resetMessage: LocalizedStringKey = "Some changes take effect when the machine is reset."
    /// More about what Restore Defaults does, for the confirmation.
    var restoreMessage: LocalizedStringResource?
    /// Ask before restoring even if nothing that waits for a reset changes.
    var alwaysConfirm = false
    @State private var confirmRestore = false
    @State private var restoreScope = SettingsPane.RestoreScope.machine

    var body: some View {
        VStack(alignment: .trailing, spacing: 10) {
            if resetPending {
                ResetNotice(model: model, message: resetMessage)
            }
            HStack {
                MachineTypeItem(name: editor.kind.displayName)
                Spacer()
                if pane.preferenceKeys.isEmpty {
                    Button("Restore Defaults") { requestRestore(.machine) }
                        .disabled(!canRestore(.machine))
                        .help(SettingsScope.machine(editor.kind).help)
                } else {
                    Menu("Restore Defaults") {
                        restoreItem(.shared, label: .shared)
                        restoreItem(.machine, label: .machine(editor.kind))
                        Divider()
                        Button("Entire Pane") { requestRestore(.all) }
                            .disabled(!canRestore(.all))
                    }
                    .fixedSize()
                    .disabled(!canRestore(.machine) && !canRestore(.shared))
                    .help("Choose which settings to restore in this pane.")
                }
            }
        }
        .frame(maxWidth: .infinity, alignment: .trailing)
        .padding(.horizontal, 20)
        .padding(.vertical, 12)
        .settingsBarBackground(edge: .bottom)
        // For the self-test: the footer must lie inside the window.
        .background(FooterAnchor())
        // The alert does not reset the machine; Reset Now does. Cancel is the
        // default button, so that Return keeps the settings.
        // A short title, so that it does not wrap in the alert's narrow
        // width; the message names the pane.
        .confirmationDialog("Restore Defaults?", isPresented: $confirmRestore) {
            Button("Restore Defaults", role: .destructive) { restore(restoreScope) }
            Button("Cancel", role: .cancel) {}
                .keyboardShortcut(.defaultAction)
        } message: {
            Text(confirmationMessage)
        }
    }

    private func restoreItem(_ scope: SettingsPane.RestoreScope, label: SettingsScope) -> some View {
        Button {
            requestRestore(scope)
        } label: {
            Label(label.title, systemImage: label.symbol)
        }
        .disabled(!canRestore(scope))
    }

    private var includesRSBackend: Bool {
        pane == .machine && editor.catalog.hasFeature(.rs)
    }

    func canRestore(_ scope: SettingsPane.RestoreScope) -> Bool {
        if scope != .shared {
            guard editor.isLoaded else { return false }
            if includesRSBackend {
                guard !model.isSwitchingRSBackend else { return false }
                if model.preferences.rsBackend != AppPreferences.defaults.rsBackend { return true }
            }
        }
        return !pane.isAtDefaults(editor.settings, model.preferences, scope: scope)
    }

    private func requestRestore(_ scope: SettingsPane.RestoreScope) {
        if alwaysConfirm || scope == .all || pane.restoreTakesEffectAtReset(editor.settings, scope: scope) {
            restoreScope = scope
            confirmRestore = true
        } else {
            restore(scope)
        }
    }

    private var confirmationMessage: String {
        let target: String
        switch restoreScope {
        case .shared:
            return String(localized: "Restore the shared settings in \(pane.title) for both modes?")
        case .machine:
            target = String(localized: "Only the \(editor.kind.displayName) settings in \(pane.title) will be restored.")
        case .all:
            target = String(localized: "Both the shared and \(editor.kind.displayName) settings in \(pane.title) will be restored.")
        }
        guard pane.restoreTakesEffectAtReset(editor.settings, scope: restoreScope) else { return target }
        let more = String(localized: restoreMessage ?? "Some changes take effect when the machine is reset.")
        return joinedSentences([target, more])
    }

    /// Show the reset offer on the panes affected by a change. An edit to
    /// a different pane must not make a shared preference look pending.
    var resetPending: Bool {
        let pending = Set(model.pendingResetChanges)
        guard !pending.isEmpty else { return false }
        if !pending.isDisjoint(with: pane.resetKeys) { return true }
        if includesRSBackend && (pending.contains("USE_BIOS") || !pending.isDisjoint(with: model.windows2000Changes)) {
            return true
        }
        if pane == .advanced {
            return !pending.isDisjoint(with: SettingsPane.advancedAlsoShows)
        }
        if pane == .drives, editor.catalog.hardDiskSlots.contains(where: { pending.contains("\($0)") }) {
            return true
        }
        // The DIP switches live in Advanced. Only two bits also affect
        // controls elsewhere, for the CPU/memory and IDE respectively.
        let tracker = model.resetTracker
        guard pending.contains("DIPswtch"),
              let value = tracker.guestEdits["DIPswtch"] ?? tracker.baseline["DIPswtch"] else { return false }
        let before = MachineSettings(values: ["DIPswtch": value], kind: editor.kind)
        switch pane {
        case .machine: return before.selectsV30 != editor.applied.selectsV30
        case .drives: return before.ideEnabled != editor.applied.ideEnabled
        default: return false
        }
    }

    func restore(_ scope: SettingsPane.RestoreScope) {
        guard canRestore(scope) else { return }
        let resetFont = pane == .general && scope != .shared && !editor.settings[text: "fontfile"].isEmpty
        editor.restoreDefaults(pane, preferences: model.preferences, scope: scope)
        if scope != .shared && includesRSBackend {
            Task { await model.selectRSBackend(AppPreferences.defaults.rsBackend) }
        }
        if scope != .machine { model.applyPreferences() }
        if resetFont { model.useROMFolderFont() }
    }
}

/// A line under controls NP2A shows but cannot offer yet.
struct UnsupportedNote: View {
    var text: LocalizedStringKey = "Not supported in this build."

    var body: some View {
        Label {
            Text(text)
        } icon: {
            Image(systemName: "info.circle")
        }
        .font(.callout)
        .foregroundStyle(.secondary)
    }
}

/// A sheet of settings that a pane opens: changes apply at once; Done
/// closes it, and the Restore button sets the sheet's settings, and no
/// others, to their defaults.
struct SettingsSheet<Content: View>: View {
    let title: LocalizedStringKey
    let restoreTitle: LocalizedStringKey
    var keys: [String] = []
    let editor: MachineSettingsEditor
    /// For boards that share only some bits of a setting.
    var machineDefaults: MachineSettings?
    /// The tallest the settings get before they scroll.
    var maxFormHeight: CGFloat = 560
    /// A sheet of preferences instead of machine settings: what its
    /// restore button does, and whether they are at their defaults.
    var preferences: (restore: () -> Void, isAtDefaults: Bool)?
    @ViewBuilder let content: Content
    @Environment(\.dismiss) private var dismiss
    /// The settings' height, measured once when the sheet opens.
    @State private var formHeight: CGFloat?
    #if DEBUG
    @Environment(\.settingsSheetPreviewHeight) private var previewHeight
    #endif

    private var maxHeight: CGFloat {
        #if DEBUG
        previewHeight ?? maxFormHeight
        #else
        maxFormHeight
        #endif
    }

    var body: some View {
        VStack(spacing: 0) {
            SettingsHeader(title: Text(title), scope: preferences == nil ? .machine(editor.kind) : .shared)
                .font(.headline)
                .padding(.horizontal, 20)
                .padding(.top, 16)
            Form {
                content
            }
            .formStyle(.grouped)
            .disabled(preferences == nil && !editor.isLoaded)
            .onScrollGeometryChange(for: CGFloat.self) { geometry in
                (geometry.contentSize.height + geometry.contentInsets.top + geometry.contentInsets.bottom).rounded(.up)
            } action: { _, height in
                // Measured once: a sheet that keeps following its content's
                // height can make AppKit lay the window out again and
                // again. The settings in these sheets do not come and go.
                if formHeight == nil, height > 0 {
                    formHeight = height
                }
            }
            .frame(height: min(formHeight ?? 240, maxHeight))
            HStack {
                if let preferences {
                    Button(restoreTitle) { preferences.restore() }
                        .disabled(preferences.isAtDefaults)
                } else if let machineDefaults {
                    Button(restoreTitle) { editor.settings = machineDefaults }
                        .disabled(!editor.isLoaded || editor.settings == machineDefaults)
                } else {
                    Button(restoreTitle) { editor.restoreDefaults(of: keys) }
                        .disabled(!editor.isLoaded || editor.isAtDefaults(keys))
                }
                Spacer()
                Button("Done") { dismiss() }
                    .keyboardShortcut(.defaultAction)
            }
            .padding(.horizontal, 20)
            .padding(.vertical, 14)
        }
        .frame(width: 560)
        .fixedSize(horizontal: false, vertical: true)
    }
}

#if DEBUG
extension EnvironmentValues {
    /// A taller fixed height for previews that show a whole sheet.
    @Entry var settingsSheetPreviewHeight: CGFloat? = nil
}
#endif

/// Names of hard disk slots for people, numbered from 0 as NP2kai for
/// Windows and the Hard Disk menu name them (SASI #0...#1 or IDE #0...#3, SCSI #0...#3; the
/// np2a.ini keys IDE1TYPE...IDE4TYPE belong to IDE #0...#3), IDE units with
/// their place on the two IDE channels.
@MainActor
enum DiskSlotName {
    static func name(_ slot: DiskSlot, machine: CoreKind) -> String {
        guard machine == .pc9821 else { return DriveNames.slot(slot, machine: machine) }
        return switch slot {
        case .ide(0): String(localized: "IDE #0 (Primary Master)")
        case .ide(1): String(localized: "IDE #1 (Primary Slave)")
        case .ide(2): String(localized: "IDE #2 (Secondary Master)")
        case .ide(3): String(localized: "IDE #3 (Secondary Slave)")
        case .ide, .scsi: DriveNames.slot(slot, machine: machine)
        }
    }
}

/// Sizes a settings pane (a grouped Form, which scrolls) to the height of
/// its content, so that the Settings window fits each pane as it switches
/// panes; a pane taller than the screen allows
/// (SettingsWindowLayout.maxPaneHeight) scrolls, under its footer, which
/// stays in place.
struct SettingsPaneHeight: ViewModifier {
    /// Keep the height the pane has (the Advanced pane while its search
    /// filters it), so that the window does not change size as the
    /// content does; a pane opened that way takes the tallest height.
    var holdsHeight = false
    @State private var contentHeight: CGFloat?
    private let layout = SettingsWindowLayout.shared

    func body(content: Content) -> some View {
        content
            // The footer and search bars stay opaque over what scrolls
            // under them.
            .scrollEdgeEffectStyle(.hard, for: .vertical)
            .onScrollGeometryChange(for: CGFloat.self) { geometry in
                geometry.contentSize.height + geometry.contentInsets.top + geometry.contentInsets.bottom
            } action: { _, height in
                guard !holdsHeight else { return }
                // Whole points: fractions that come and go as the window is
                // laid out must not resize it again.
                let rounded = height.rounded(.up)
                if rounded != contentHeight {
                    contentHeight = rounded
                }
            }
            .frame(height: min(holdsHeight ? contentHeight ?? .infinity : contentHeight ?? 360, layout.maxPaneHeight))
            .onGeometryChange(for: CGFloat.self) { $0.size.height } action: { height in
                layout.paneHeight = height
            }
    }
}

/// Keeps the Settings window on its screen: the panes are at most as tall
/// as the screen's visible area allows (less a margin and the window's
/// title bar, tab bar and padding), and the window moves back onto the
/// screen when a taller pane makes it grow past the bottom (it grows
/// downwards from its top).
@MainActor
@Observable
final class SettingsWindowLayout {
    static let shared = SettingsWindowLayout()
    /// Room kept from the edges of the visible area.
    static let margin: CGFloat = 20

    /// Window height outside the pane, measured once the window is laid
    /// out.
    private(set) var chrome: CGFloat = 140
    /// Bumped when the window moves to another screen.
    private var screenChanges = 0
    /// A visible frame to fit instead of the window's screen's (the
    /// self-test's simulated screens).
    var visibleFrameOverride: CGRect?
    /// The pane's height as laid out.
    @ObservationIgnored var paneHeight: CGFloat = 0
    @ObservationIgnored weak var window: NSWindow?
    /// The footer of the pane shown last (the self-test checks that it
    /// lies inside the window).
    @ObservationIgnored weak var footerView: NSView?

    var visibleFrame: CGRect {
        _ = screenChanges
        return visibleFrameOverride ?? window?.screen?.visibleFrame ?? NSScreen.main?.visibleFrame
            ?? CGRect(x: 0, y: 0, width: 1280, height: 800)
    }

    #if DEBUG
    /// Previews: a pane height to allow instead (a whole pane, unscrolled).
    var maxPaneHeightOverride: CGFloat?
    #endif

    var maxPaneHeight: CGFloat {
        #if DEBUG
        if let maxPaneHeightOverride { return maxPaneHeightOverride }
        #endif
        return WindowPlacement.maxContentHeight(visibleHeight: visibleFrame.height, chrome: chrome,
                                                margin: Self.margin, minimum: 240, maximum: 760)
    }

    /// The window resized (another pane) or moved to another screen.
    func windowChanged(_ window: NSWindow, screenChanged: Bool = false) {
        if screenChanged { screenChanges += 1 }
        keepOnScreen(window)
        // Measured on the next turn, when the pane has its new height.
        DispatchQueue.main.async { [weak self, weak window] in
            guard let self, let window, self.paneHeight > 0 else { return }
            let measured = (window.frame.height - self.paneHeight).rounded()
            if (40...320).contains(measured), abs(measured - self.chrome) >= 2 {
                self.chrome = measured
            }
        }
    }

    func keepOnScreen(_ window: NSWindow) {
        let placed = WindowPlacement.keepInside(window.frame, visible: visibleFrame, margin: Self.margin)
        if placed.origin != window.frame.origin {
            window.setFrameOrigin(placed.origin)
        }
    }
}

/// An empty view behind a pane's footer, so that the self-test can find
/// where the footer is in the window.
struct FooterAnchor: NSViewRepresentable {
    func makeNSView(context: Context) -> AnchorView { AnchorView() }
    func updateNSView(_ view: AnchorView, context: Context) {}

    final class AnchorView: NSView {
        override func viewDidMoveToWindow() {
            super.viewDidMoveToWindow()
            if window != nil {
                SettingsWindowLayout.shared.footerView = self
            }
        }
    }
}

/// Hands the Settings window to SettingsWindowLayout and tells it when the
/// window resizes or changes screens.
struct SettingsWindowObserver: NSViewRepresentable {
    func makeNSView(context: Context) -> ObserverView { ObserverView() }
    func updateNSView(_ view: ObserverView, context: Context) {}

    final class ObserverView: NSView {
        private var observers: [any NSObjectProtocol] = []

        override func viewDidMoveToWindow() {
            super.viewDidMoveToWindow()
            observers.forEach(NotificationCenter.default.removeObserver)
            observers = []
            guard let window else { return }
            SettingsWindowLayout.shared.window = window
            let center = NotificationCenter.default
            observers.append(center.addObserver(forName: NSWindow.didResizeNotification, object: window,
                                                queue: .main) { [weak self] _ in
                MainActor.assumeIsolated { self?.changed(screen: false) }
            })
            observers.append(center.addObserver(forName: NSWindow.didChangeScreenNotification, object: window,
                                                queue: .main) { [weak self] _ in
                MainActor.assumeIsolated { self?.changed(screen: true) }
            })
            DispatchQueue.main.async { [weak self] in self?.changed(screen: false) }
        }

        private func changed(screen: Bool) {
            guard let window else { return }
            SettingsWindowLayout.shared.windowChanged(window, screenChanged: screen)
        }
    }
}

/// A number with a unit that can be typed or stepped, its value at the
/// trailing edge as in the other rows (the New Disk sheet's size, the core
/// buffer).
struct NumberFieldRow: View {
    let title: LocalizedStringKey
    @Binding var value: Int
    let range: ClosedRange<Int>
    var step = 1
    /// The unit after the field ("MB", "ms"), not translated.
    let unit: String

    var body: some View {
        LabeledContent(title) {
            HStack(spacing: 6) {
                TextField(title, value: clamped, format: .number.grouping(.never))
                    .labelsHidden()
                    .multilineTextAlignment(.trailing)
                    .textFieldStyle(.roundedBorder)
                    .frame(width: 80)
                Text(verbatim: unit)
                    .foregroundStyle(.secondary)
                Stepper(title, value: $value, in: range, step: step)
                    .labelsHidden()
            }
        }
    }

    /// Typed values beyond the range snap to its ends.
    private var clamped: Binding<Int> {
        Binding(get: { value }, set: { value = min(max($0, range.lowerBound), range.upperBound) })
    }
}

extension View {
    /// A pane as one element named after it, so that VoiceOver and the
    /// accessibility tree tell which pane is shown.
    func settingsPane(_ pane: SettingsPane) -> some View {
        accessibilityElement(children: .contain)
            .accessibilityLabel(Text(pane.title))
    }

    /// The background of a bar pinned over a pane's scrolling settings (the
    /// footer, the Advanced search field): the window's bar material, which
    /// nothing under it shows through legibly, and a separator on the side
    /// the settings are.
    func settingsBarBackground(edge: VerticalEdge) -> some View {
        background(.bar)
            .overlay(alignment: edge == .top ? .bottom : .top) {
                Divider()
            }
    }

    /// Indents a row under the switch it depends on, as the MIDI boards'
    /// switches are, and disables it while that switch is off (see
    /// unavailableRow), with a tooltip that names the switch.
    func dependentRow(on parent: LocalizedStringResource, isOn: Bool) -> some View {
        unavailableRow(!isOn, help: Text("Turn on “\(String(localized: parent))” to change this."))
            .padding(.leading, 16)
    }

    /// Disables a row and dims its label with the control: a Form leaves
    /// the label of a disabled switch as it is, so a switch that is off
    /// looks no different from an enabled one. While disabled, the tooltip
    /// says why (help; none where the row's caption says it).
    func unavailableRow(_ isUnavailable: Bool, help: Text? = nil) -> some View {
        disabled(isUnavailable)
            .foregroundStyle(isUnavailable ? AnyShapeStyle(.tertiary) : AnyShapeStyle(.primary))
            .help(isUnavailable ? help ?? Text(verbatim: "") : Text(verbatim: ""))
    }

    /// A row of a setting this build does not support (unavailableRow);
    /// the section's UnsupportedNote says more.
    func unsupportedRow() -> some View {
        unavailableRow(true, help: Text("Not supported in this build."))
    }
}

/// Hexadecimal for labels ("0x" is not used: PC-98 manuals write 0188h).
func hexLabel(_ value: Int, digits: Int = 4) -> String {
    String(value, radix: 16, uppercase: true).leftPadded(to: digits) + "h"
}

extension String {
    func leftPadded(to length: Int) -> String {
        count >= length ? self : String(repeating: "0", count: length - count) + self
    }
}
