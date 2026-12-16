//
// MainWindowView.swift: the main window: screen, toolbar, alerts.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI

struct MainWindowView: View {
    @Bindable var model: AppModel
    @State private var window: NSWindow?
    @State private var isFullScreen = false
    @State private var isDropTargeted = false

    var body: some View {
        screen
            .frame(minWidth: 320, minHeight: 200)
            .background(.black)
            .overlay(alignment: .top) { captureHint }
            .overlay(alignment: .bottom) { bannerView }
            .overlay {
                if isDropTargeted {
                    RoundedRectangle(cornerRadius: 8)
                        .strokeBorder(Color.accentColor, lineWidth: 4)
                        .padding(4)
                        .allowsHitTesting(false)
                }
            }
            .dropDestination(for: URL.self) { urls, _ in
                model.open(urls)
                return !urls.isEmpty
            } isTargeted: { isDropTargeted = $0 }
            .navigationTitle(model.windowTitle)
            .navigationSubtitle(model.windowSubtitle)
            .toolbar(id: "main") { MainToolbar(model: model) }
            .background(WindowAccessor(window: $window))
            .onChange(of: window) { _, window in configure(window) }
            .onChange(of: model.session.screenSize) { _, _ in updateAspectRatio() }
            .onChange(of: model.preferences.aspect) { _, _ in
                model.applyPreferences()
                updateAspectRatio()
            }
            .onChange(of: model.preferences.filter) { _, _ in model.applyPreferences() }
            .onChange(of: model.session.runState) { _, _ in model.updateActivity() }
            .onReceive(NotificationCenter.default.publisher(for: NSWindow.didEnterFullScreenNotification)) { note in
                if note.object as? NSWindow === window { setFullScreen(true) }
            }
            .onReceive(NotificationCenter.default.publisher(for: NSWindow.didExitFullScreenNotification)) { note in
                if note.object as? NSWindow === window { setFullScreen(false) }
            }
            .onReceive(NotificationCenter.default.publisher(for: .np2aZoom)) { note in
                if let zoom = note.object as? Double { setZoom(zoom) }
            }
            .alert(model.alert?.title ?? "", isPresented: alertBinding, presenting: model.alert) { _ in
                Button("OK") { model.alert = nil }
            } message: { notice in
                Text(notice.message)
            }
            // The person chose Machine > Reset…, so, as for Empty Trash in the
            // HIG (Alerts > Buttons), Reset is the default button (Return)
            // without the destructive style; Esc and Command-period cancel.
            .confirmationDialog("Reset the machine?", isPresented: $model.confirmReset) {
                Button("Reset") { model.reset() }
                    .keyboardShortcut(.defaultAction)
                Button("Cancel", role: .cancel) {}
            } message: {
                Text("Unsaved work in the emulated machine will be lost.")
            }
            // Here the reset is NP2A's suggestion, not what the person chose
            // (attaching a disk), so Reset Now keeps the destructive style and
            // is not the default; no button is, so that Return cannot reset
            // by accident. Esc chooses Later.
            .confirmationDialog("Reset to use the new hard disk?", isPresented: $model.confirmResetAfterAttach) {
                Button("Reset Now", role: .destructive) { model.reset() }
                Button("Later", role: .cancel) {}
            } message: {
                Text("Hard disk changes take effect when the machine is reset. Unsaved work in the emulated machine will be lost if you reset now.")
            }
            .sheet(isPresented: $model.showNewDisk) {
                NewDiskSheet(model: model)
            }
    }

    @ViewBuilder private var screen: some View {
        if let renderer = model.renderer {
            EmulatorScreenView(renderer: renderer, input: model.input)
                .accessibilityLabel("PC-98 screen")
        } else {
            ContentUnavailableView("Metal Unavailable", systemImage: "display.trianglebadge.exclamationmark",
                                   description: Text("This Mac cannot show the emulated screen."))
        }
        if let error = model.startupError {
            ContentUnavailableView("The Emulator Could Not Start", systemImage: "exclamationmark.triangle",
                                   description: Text(error))
                .background(.regularMaterial)
        }
    }

    @ViewBuilder private var captureHint: some View {
        if model.input.isMouseCaptured {
            Label("Mouse captured. Press ⇧⌘M to release.", systemImage: "cursorarrow.rays")
                .font(.callout)
                .padding(.horizontal, 12)
                .padding(.vertical, 6)
                .background(.regularMaterial, in: Capsule())
                .padding(.top, 8)
                .transition(.opacity)
                .allowsHitTesting(false)
        }
    }

    @ViewBuilder private var bannerView: some View {
        if let banner = model.banner {
            HStack(spacing: 8) {
                Image(systemName: "info.circle")
                VStack(alignment: .leading) {
                    Text(banner.title).font(.headline)
                    Text(banner.message).font(.callout)
                }
                Button {
                    model.banner = nil
                } label: {
                    Image(systemName: "xmark.circle.fill")
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Dismiss")
            }
            .padding(10)
            .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 10))
            .padding(12)
            .task(id: banner.id) {
                try? await Task.sleep(for: .seconds(5))
                if model.banner?.id == banner.id { model.banner = nil }
            }
        }
    }

    private var alertBinding: Binding<Bool> {
        Binding(get: { model.alert != nil }, set: { if !$0 { model.alert = nil } })
    }

    // MARK: Window

    private func configure(_ window: NSWindow?) {
        guard let window else { return }
        window.tabbingMode = .disallowed
        window.collectionBehavior.insert(.fullScreenPrimary)
        updateAspectRatio()
    }

    private func setFullScreen(_ on: Bool) {
        isFullScreen = on
        model.renderer?.integerScaling = on && model.preferences.integerScalingInFullScreen
        updateAspectRatio()
    }

    /// Keeps the window's screen area at the picture's aspect ratio while
    /// resizing (not in full screen, where the picture is letterboxed).
    private func updateAspectRatio() {
        guard let window, !isFullScreen else { return }
        let size = ScreenGeometry.displaySize(model.session.screenSize, aspect: model.preferences.aspect)
        guard size.width > 0, size.height > 0 else { return }
        let chrome = toolbarHeight(window)
        // contentAspectRatio covers the whole content view, which includes
        // the toolbar area; resize increments keep the ratio of the screen.
        window.contentAspectRatio = NSSize(width: size.width, height: size.height + chrome * size.width / max(window.frame.width, 1))
        window.contentMinSize = NSSize(width: size.width / 2, height: size.height / 2 + chrome)
    }

    private func toolbarHeight(_ window: NSWindow) -> CGFloat {
        guard let contentView = window.contentView else { return 0 }
        return max(0, contentView.frame.height - window.contentLayoutRect.height)
    }

    /// Resizes the window so that the screen shows at zoom x the picture's
    /// display size (0 = fit the screen).
    private func setZoom(_ zoom: Double) {
        guard let window, !isFullScreen else { return }
        let picture = ScreenGeometry.displaySize(model.session.screenSize, aspect: model.preferences.aspect)
        let chrome = toolbarHeight(window)
        var target: NSSize
        if zoom > 0 {
            target = NSSize(width: picture.width * zoom, height: picture.height * zoom)
        } else {
            let visible = window.screen?.visibleFrame.size ?? NSSize(width: 1280, height: 800)
            let frameChrome = window.frame.height - (window.contentView?.frame.height ?? 0)
            let available = NSSize(width: visible.width, height: visible.height - chrome - frameChrome)
            target = ScreenGeometry.fit(picture, in: available).size
        }
        target.height += chrome
        let aspect = window.contentAspectRatio
        window.contentAspectRatio = .zero
        var frame = window.frameRect(forContentRect: NSRect(origin: .zero, size: target))
        frame.origin = NSPoint(x: window.frame.minX, y: window.frame.maxY - frame.height)
        if let visible = window.screen?.visibleFrame {
            frame.origin.x = min(max(frame.origin.x, visible.minX), max(visible.maxX - frame.width, visible.minX))
            frame.origin.y = min(max(frame.origin.y, visible.minY), visible.maxY - frame.height)
        }
        window.setFrame(frame, display: true, animate: true)
        window.contentAspectRatio = aspect
        updateAspectRatio()
    }
}

extension Notification.Name {
    /// Posted by the View menu with the zoom factor (Double; 0 = fit).
    static let np2aZoom = Notification.Name("NP2AZoom")
}

/// Hands the hosting NSWindow to SwiftUI.
struct WindowAccessor: NSViewRepresentable {
    @Binding var window: NSWindow?

    func makeNSView(context: Context) -> NSView {
        let view = NSView()
        DispatchQueue.main.async { window = view.window }
        return view
    }

    func updateNSView(_ view: NSView, context: Context) {
        if view.window !== window {
            DispatchQueue.main.async { window = view.window }
        }
    }
}
