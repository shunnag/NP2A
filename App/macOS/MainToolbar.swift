//
// MainToolbar.swift: the main window's toolbar.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI

private extension Image {
    /// Keep the symbol's native layout size for AppKit's toolbar and menu
    /// indicator. Draw the artwork a little smaller inside the same button.
    var insetToolbarIcon: some View {
        hidden().overlay {
            self.resizable()
                .scaledToFit()
                .frame(width: 16, height: 16)
        }
    }
}

/// Controls only: what the machine is doing (drive lamps, speed) is in the
/// status bar.
struct MainToolbar: CustomizableToolbarContent {
    let model: AppModel

    var body: some CustomizableToolbarContent {
        ToolbarItem(id: "run", placement: .navigation) {
            Button {
                model.togglePause()
            } label: {
                if model.isPaused {
                    Label("Run", systemImage: "play.fill")
                } else {
                    Label("Pause", systemImage: "pause.fill")
                }
            }
            .help(model.isPaused ? "Resume the machine" : "Pause the machine")
            .disabled(!model.session.isRunning)
        }
        ToolbarItem(id: "reset", placement: .navigation) {
            Button {
                model.requestReset()
            } label: {
                Label("Reset", systemImage: "arrow.counterclockwise")
            }
            .help("Reset the machine")
            .disabled(!model.session.isRunning)
        }
        ToolbarItem(id: "fdd1") {
            FloppyToolbarItem(model: model, drive: 0)
        }
        ToolbarItem(id: "fdd2") {
            FloppyToolbarItem(model: model, drive: 1)
        }
        ToolbarItem(id: "hdd") {
            HardDiskToolbarItem(model: model)
        }
        ToolbarItem(id: "cd") {
            CDToolbarItem(model: model)
                // Removed with Customize Toolbar, or hidden: the Hard Disk
                // button lists the drive again.
                .onAppear { model.isCDToolbarButtonShown = true }
                .onDisappear { model.isCDToolbarButtonShown = false }
        }
        .hidden(model.session.cdDrive == nil)
        ToolbarItem(id: "volume") {
            VolumeControl(preferences: model.preferences, model: model)
        }
        ToolbarSpacer(.fixed)
        ToolbarItem(id: "clickToCapture") {
            ClickToCaptureButton(isOn: Bindable(model).clickToCapture, seamless: model.input.usesSeamlessMouse)
        }
        ToolbarItem(id: "mouse") {
            Toggle(isOn: Binding(get: { model.input.isMouseCaptured },
                                 set: { model.input.setMouseCaptured($0) })) {
                Label {
                    Text("Capture Mouse")
                } icon: {
                    Image(systemName: "computermouse").insetToolbarIcon
                }
            }
            .help("Capture the mouse for the PC-98 (⇧⌘M)")
            .disabled(!model.isRunning)
        }
        .defaultCustomization(.hidden)
    }
}

/// Controls what the next screen click does. The optional mouse button
/// above and ⇧⌘M still capture or release the pointer directly.
private struct ClickToCaptureButton: View {
    @Binding var isOn: Bool
    var seamless = false

    var body: some View {
        Toggle(isOn: $isOn) {
            Label {
                Text("Capture on Click")
            } icon: {
                Image(systemName: isOn ? "cursorarrow.rays" : seamless ? "cursorarrow.motionlines" : "cursorarrow")
                    .insetToolbarIcon
                    .frame(width: 18)
            }
        }
        .toggleStyle(.button)
        .help(seamless ? Text("Seamless mouse via the NP21/W driver. Press ⇧⌘M for relative movement.") : isOn
            ? Text("Clicking the screen captures the mouse. Press ⇧⌘M to release it.")
            : Text("Clicking the screen only gives it focus. Press ⇧⌘M to capture the mouse."))
        .accessibilityLabel("Click the screen to capture the mouse")
        .accessibilityValue(isOn ? Text("On") : Text("Off"))
    }
}

/// A drive's toolbar control: a pull-down menu labelled with the drive's
/// symbol and title, from plain values.
struct DriveToolbarMenu<Content: View>: View {
    let title: String
    let icon: DriveIcon
    let help: String
    let accessibilityLabel: Text
    let accessibilityValue: Text
    @ViewBuilder let content: () -> Content

    var body: some View {
        Menu(content: content) {
            Label {
                Text(title)
            } icon: {
                icon.image.insetToolbarIcon
            }
        }
        .menuIndicator(.visible)
        .help(help)
        .accessibilityLabel(accessibilityLabel)
        .accessibilityValue(accessibilityValue)
    }
}

/// A floppy drive: the disk's name (or the drive's) and the drive's menu;
/// takes disk images dropped on it.
struct FloppyToolbarItem: View {
    let model: AppModel
    let drive: Int
    @State private var isTargeted = false

    var body: some View {
        let url = model.session.floppies[drive].url
        DriveToolbarMenu(title: url?.lastPathComponent ?? String(localized: "FDD\(drive + 1)"),
                         icon: .floppy(drive: drive, hasDisk: url != nil),
                         help: DriveNames.floppy(drive, url: url),
                         accessibilityLabel: Text("Floppy drive \(drive + 1)"),
                         accessibilityValue: Text(url?.lastPathComponent ?? String(localized: "Empty"))) {
            DriveMenuContent(model: model, drive: drive)
        }
        .dropDestination(for: URL.self) { urls, _ in
            guard !urls.isEmpty, urls.allSatisfy({ DiskImageKind.detect($0) == .floppy }),
                  model.session.driveStatus.floppyInstalled(drive) else { return false }
            model.open(urls, firstDrive: drive)
            return true
        } isTargeted: { isTargeted = $0 }
        .disabled(!model.session.driveStatus.floppyInstalled(drive))
        .background(isTargeted ? Color.accentColor.opacity(0.25) : .clear, in: RoundedRectangle(cornerRadius: 6))
    }
}

/// The hard disk slots and the CD-ROM drive, as in the Drives menu.
struct HardDiskToolbarItem: View {
    let model: AppModel

    var body: some View {
        let summary = model.hardDiskSummary
        // A drive with a warning badge while NP2A cannot open an image (the
        // menu marks which).
        let icon = !model.hardDiskProblems.isEmpty ? "externaldrive.fill.trianglebadge.exclamationmark"
            : summary.isEmpty ? "internaldrive" : "internaldrive.fill"
        DriveToolbarMenu(title: String(localized: "Hard Disk"),
                         icon: .system(icon),
                         help: summary.isEmpty ? String(localized: "No hard disk images")
                                               : summary.joined(separator: "\n"),
                         accessibilityLabel: Text("Hard Disk"),
                         accessibilityValue: Text(summary.isEmpty ? String(localized: "No hard disk images")
                                                                  : summary.joined(separator: ", "))) {
            HardDiskMenuContent(model: model, includesCD: !model.isCDToolbarButtonShown)
        }
    }
}

/// The CD-ROM drive: the disc's name (or the drive's) and the drive's menu.
struct CDToolbarItem: View {
    let model: AppModel

    var body: some View {
        let name = model.session.cdPath.map(DriveNames.fileName)
        DriveToolbarMenu(title: name ?? String(localized: "CD-ROM"),
                         icon: .system(name == nil ? "opticaldisc" : "opticaldisc.fill"),
                         help: DriveNames.cd(path: model.session.cdPath),
                         accessibilityLabel: Text("CD-ROM drive"),
                         accessibilityValue: Text(name ?? String(localized: "Empty"))) {
            CDMenuContent(model: model)
        }
    }
}

private struct VolumeLabel: View {
    let isMuted: Bool

    var body: some View {
        Label {
            Text("Volume")
        } icon: {
            Image(systemName: isMuted ? "speaker.slash.fill" : "speaker.wave.2.fill").insetToolbarIcon
        }
    }
}

struct VolumeControl: View {
    @Bindable var preferences: AppPreferences
    let model: AppModel
    @State private var showSlider = false

    var body: some View {
        Button {
            showSlider.toggle()
        } label: {
            VolumeLabel(isMuted: preferences.isMuted)
        }
        .help("Volume")
        .popover(isPresented: $showSlider, arrowEdge: .bottom) {
            HStack {
                Toggle("Mute", isOn: $preferences.isMuted)
                    .toggleStyle(.button)
                Slider(value: $preferences.volume, in: 0...1) {
                    Text("Volume")
                }
                .frame(width: 160)
            }
            .padding()
            .onChange(of: preferences.volume) { _, _ in model.applyPreferences() }
            .onChange(of: preferences.isMuted) { _, _ in model.applyPreferences() }
        }
    }
}


// MARK: - Previews

/// The drive items in a window toolbar, with sample values, in one display
/// mode (and, deprecated but still honoured here, size mode).
private struct ToolbarPreview: View {
    var displayMode: NSToolbar.DisplayMode = .iconOnly
    var smallSize = false
    @State private var clickToCapture = true
    /// The hard disk item as while NP2A cannot open an image.
    var hardDiskWarning = false

    private func floppy(_ title: String, _ icon: DriveIcon) -> some View {
        DriveToolbarMenu(title: title, icon: icon, help: title,
                         accessibilityLabel: Text(verbatim: title), accessibilityValue: Text(verbatim: "")) {
            Button("Open…") {}
        }
    }

    var body: some View {
        Color.black
            .frame(width: 760, height: 40)
            .toolbar {
                ToolbarItem(placement: .navigation) {
                    Button {} label: { Label("Pause", systemImage: "pause.fill") }
                }
                ToolbarItem(placement: .navigation) {
                    Button {} label: { Label("Reset", systemImage: "arrow.counterclockwise") }
                }
                ToolbarItem {
                    floppy("SYSTEM.D88", .floppy(drive: 0, hasDisk: true))
                }
                ToolbarItem {
                    floppy(String(localized: "FDD\(2)"), .floppy(drive: 1, hasDisk: false))
                }
                ToolbarItem {
                    DriveToolbarMenu(title: String(localized: "Hard Disk"),
                                     icon: .system(hardDiskWarning ? "externaldrive.fill.trianglebadge.exclamationmark" : "internaldrive.fill"),
                                     help: "IDE #0: GAME.HDI",
                                     accessibilityLabel: Text(verbatim: "Hard Disk"), accessibilityValue: Text(verbatim: "")) {
                        Button("Open…") {}
                    }
                }
                ToolbarItem {
                    DriveToolbarMenu(title: "GAME.ISO", icon: .system("opticaldisc.fill"), help: "CD-ROM: GAME.ISO",
                                     accessibilityLabel: Text(verbatim: "CD-ROM"), accessibilityValue: Text(verbatim: "")) {
                        Button("Open…") {}
                    }
                }
                ToolbarItem {
                    Button {} label: { VolumeLabel(isMuted: false) }
                }
                ToolbarSpacer(.fixed)
                ToolbarItem {
                    ClickToCaptureButton(isOn: $clickToCapture)
                }
            }
            .background(ToolbarModeSetter(displayMode: displayMode, smallSize: smallSize))
    }
}

/// Sets the preview window's toolbar display mode, without saving it.
private struct ToolbarModeSetter: NSViewRepresentable {
    let displayMode: NSToolbar.DisplayMode
    let smallSize: Bool

    func makeNSView(context: Context) -> NSView {
        let view = NSView()
        apply(view, attempts: 40)
        return view
    }

    func updateNSView(_ view: NSView, context: Context) {
        apply(view, attempts: 40)
    }

    /// The toolbar appears after the view: tries again until it is there.
    private func apply(_ view: NSView, attempts: Int) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.05) {
            guard let toolbar = view.window?.toolbar else {
                if attempts > 0 { apply(view, attempts: attempts - 1) }
                return
            }
            toolbar.autosavesConfiguration = false
            toolbar.displayMode = displayMode
            toolbar.sizeMode = smallSize ? .small : .regular
        }
    }
}

#Preview("Toolbar, Icon Only") {
    ToolbarPreview(displayMode: .iconOnly)
}

#Preview("Toolbar, Icon and Text") {
    ToolbarPreview(displayMode: .iconAndLabel)
}

#Preview("Toolbar, Small") {
    ToolbarPreview(displayMode: .iconOnly, smallSize: true)
}

#Preview("Toolbar, Hard Disk Warning") {
    ToolbarPreview(displayMode: .iconOnly, hardDiskWarning: true)
}
