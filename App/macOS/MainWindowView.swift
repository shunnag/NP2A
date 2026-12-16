//
// MainWindowView.swift: the main window: screen, status bar, toolbar, alerts.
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

    /// Full screen shows the picture only.
    private var showsStatusBar: Bool { model.preferences.showsStatusBar && !isFullScreen }

    var body: some View {
        ScreenWithStatusBar(showsStatusBar: showsStatusBar) {
            ScreenArea(renderer: model.renderer, input: model.input, startupError: model.startupError)
        } statusBar: {
            StatusBarView(model: model)
        }
            .frame(minWidth: 320, minHeight: 200)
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
            .modifier(WindowSubtitle(model: model, statusBarShown: showsStatusBar))
            // The id names the toolbar's saved layout. Builds before the hard
            // disk and CD-ROM toolbar menus kept theirs under "main", with
            // items that no longer exist (disks, speed) and without hdd and
            // cd: under the old id such a layout would leave those out.
            .toolbar(id: "main.2") { MainToolbar(model: model) }
            .background(WindowAccessor(window: $window))
            .onChange(of: window) { _, window in configure(window) }
            .onChange(of: model.session.screenSize) { _, _ in updateAspectRatio() }
            .onChange(of: model.preferences.aspect) { _, _ in
                model.applyPreferences()
                updateAspectRatio()
            }
            .onChange(of: model.preferences.filter) { _, _ in model.applyPreferences() }
            .onChange(of: model.preferences.showsStatusBar) { _, shown in statusBarToggled(shown) }
            .onChange(of: model.session.runState) { _, _ in model.updateActivity() }
            // The bar goes before the transition, so that it does not ride
            // into full screen.
            .onReceive(NotificationCenter.default.publisher(for: NSWindow.willEnterFullScreenNotification)) { note in
                if note.object as? NSWindow === window { enterFullScreen() }
            }
            .onReceive(NotificationCenter.default.publisher(for: NSWindow.didEnterFullScreenNotification)) { note in
                if note.object as? NSWindow === window { enterFullScreen() }
            }
            .onReceive(NotificationCenter.default.publisher(for: NSWindow.didExitFullScreenNotification)) { note in
                if note.object as? NSWindow === window { exitFullScreen() }
            }
            .onReceive(NotificationCenter.default.publisher(for: NSWindow.didResizeNotification)) { note in
                if note.object as? NSWindow === window, !WindowSizing.isSettingFrame { updateAspectRatio() }
            }
            .onReceive(NotificationCenter.default.publisher(for: NSWindow.didEndLiveResizeNotification)) { note in
                if note.object as? NSWindow === window, !WindowSizing.isSettingFrame { fitToPicture() }
            }
            .onReceive(NotificationCenter.default.publisher(for: .np2aZoom)) { note in
                if let zoom = note.object as? Double { setZoom(zoom) }
            }
            .alert(model.alert?.title ?? "", isPresented: alertBinding, presenting: model.alert) { notice in
                // OK first: it is the default button, so Return only
                // dismisses the alert.
                Button("OK") { model.alert = nil }
                ForEach(notice.actions) { action in
                    Button(action.title) {
                        model.alert = nil
                        // Once the alert has gone (a panel it opens is a
                        // sheet on this window).
                        model.perform(action)
                    }
                }
            } message: { notice in
                Text(notice.message)
            }
            // Machine > Reset… (the Settings window's Reset Now asks the same).
            .modifier(ResetConfirmation(isPresented: $model.confirmReset, model: model))
            // After a hard disk change, as Machine > Reset… asks: Reset Now is
            // the default button (Return), Later the cancel button (Esc).
            .confirmationDialog(model.hardDiskResetTitle, isPresented: $model.confirmResetAfterAttach) {
                Button("Reset Now") { model.reset() }
                    .keyboardShortcut(.defaultAction)
                Button("Later", role: .cancel) {}
            } message: {
                Text("Hard disk changes take effect when the machine is reset. Unsaved work in the emulated machine will be lost if you reset now.")
            }
            .sheet(isPresented: $model.showNewDisk) {
                NewDiskSheet(model: model)
            }
    }

    private var alertBinding: Binding<Bool> {
        Binding(get: { model.alert != nil }, set: { if !$0 { model.alert = nil } })
    }

    // MARK: Window

    /// The picture's size at scale 1, in points.
    private var picture: CGSize {
        ScreenGeometry.displaySize(model.session.screenSize, aspect: model.preferences.aspect)
    }

    private func chrome(_ window: NSWindow) -> CGFloat {
        WindowSizing.chrome(window, statusBar: model.preferences.showsStatusBar)
    }

    private func configure(_ window: NSWindow?) {
        guard let window else { return }
        model.mainWindow = window
        // Listed in the Window menu under its title (SwiftUI leaves a
        // Window scene's window out of the list).
        window.isExcludedFromWindowsMenu = false
        window.tabbingMode = .disallowed
        window.collectionBehavior.insert(.fullScreenPrimary)
        if window.styleMask.contains(.fullScreen) {
            enterFullScreen()
            return
        }
        updateAspectRatio()
        // Once the toolbar is in place: the size the window had when NP2A
        // last quit, or, the first time, Actual or Double Size, whichever
        // fits (not the scene's default size, which is neither).
        Task { restoreSize() }
    }

    /// Gives the screen the width it had when the window last changed size
    /// (WindowSizing.savedScreenWidth), or 2x or 1x the picture the first
    /// time.
    private func restoreSize() {
        guard let window, !isFullScreen else { return }
        let chrome = chrome(window)
        // Previews and the self-test leave the person's saved size alone.
        if !model.isPreview, let width = WindowSizing.savedScreenWidth, picture.width > 0 {
            WindowSizing.zoom(window, picture: picture, chrome: chrome, factor: width / picture.width, animate: false)
        } else {
            let visible = window.screen?.visibleFrame.size ?? NSScreen.main?.visibleFrame.size
                ?? CGSize(width: 1280, height: 800)
            let factor = WindowSizing.initialZoom(picture: picture, chrome: chrome, frameChrome: 0, visible: visible)
            WindowSizing.zoom(window, picture: picture, chrome: chrome, factor: factor, animate: false)
            // The first launch: in the middle of the screen (later
            // launches restore the window where it was).
            WindowSizing.centre(window)
        }
        rememberSize()
    }

    /// Saves the screen's width, for the next launch.
    private func rememberSize() {
        guard let window, !isFullScreen, !model.isPreview else { return }
        WindowSizing.savedScreenWidth = WindowSizing.screenWidth(window)
    }

    private func enterFullScreen() {
        guard !isFullScreen else { return }
        isFullScreen = true
        model.isFullScreen = true
        model.renderer?.integerScaling = model.preferences.integerScalingInFullScreen
    }

    private func exitFullScreen() {
        isFullScreen = false
        model.isFullScreen = false
        model.renderer?.integerScaling = false
        // The status bar may have been shown or hidden in full screen.
        fitToPicture()
    }

    /// Keeps the window's screen area at the picture's aspect ratio while
    /// resizing (not in full screen, where the picture is letterboxed).
    private func updateAspectRatio() {
        guard let window, !isFullScreen else { return }
        WindowSizing.constrain(window, picture: picture, chrome: chrome(window))
    }

    /// Gives the screen area the picture's exact aspect ratio.
    private func fitToPicture() {
        guard let window, !isFullScreen else { return }
        WindowSizing.fit(window, picture: picture, chrome: chrome(window))
        rememberSize()
    }

    /// Resizes the window so that the screen shows at zoom x the picture's
    /// display size (0 = fit the screen).
    private func setZoom(_ zoom: Double) {
        guard let window, !isFullScreen else { return }
        WindowSizing.zoom(window, picture: picture, chrome: chrome(window), factor: zoom, animate: true)
        rememberSize()
    }

    /// The window grows or shrinks by the bar, so that the picture keeps its
    /// size. In full screen the bar is not shown; the window is fitted when
    /// it leaves full screen.
    private func statusBarToggled(_ shown: Bool) {
        guard let window, !isFullScreen else { return }
        WindowSizing.statusBarChanged(window, shown: shown, picture: picture)
    }
}

/// The window's content below the toolbar: the screen, and the status bar
/// under it. WindowSizing counts on this layout: the screen gets the whole
/// height but StatusBarMetrics.height for the bar.
struct ScreenWithStatusBar<Screen: View, StatusBar: View>: View {
    let showsStatusBar: Bool
    let screen: Screen
    let statusBar: StatusBar

    init(showsStatusBar: Bool, @ViewBuilder screen: () -> Screen, @ViewBuilder statusBar: () -> StatusBar) {
        self.showsStatusBar = showsStatusBar
        self.screen = screen()
        self.statusBar = statusBar()
    }

    var body: some View {
        VStack(spacing: 0) {
            screen
                .frame(maxWidth: .infinity, maxHeight: .infinity)
            if showsStatusBar {
                statusBar
                    .frame(height: StatusBarMetrics.height)
            }
        }
    }
}

/// The emulated screen, or what stands in for it.
struct ScreenArea: View {
    let renderer: MetalScreenRenderer?
    let input: InputController
    let startupError: String?

    var body: some View {
        ZStack {
            if let renderer {
                EmulatorScreenView(renderer: renderer, input: input,
                                   accessibilityName: String(localized: "PC-98 screen"))
            } else {
                ContentUnavailableView("Metal Unavailable", systemImage: "display.trianglebadge.exclamationmark",
                                       description: Text("This Mac cannot show the emulated screen."))
            }
            if let startupError {
                ContentUnavailableView("The Emulator Could Not Start", systemImage: "exclamationmark.triangle",
                                       description: Text(startupError))
                    .background(.regularMaterial)
            }
        }
        .background(.black)
    }
}

/// The window subtitle (AppModel.windowSubtitle(statusBarShown:)), in a
/// modifier of its own so that a notice updates only the subtitle.
struct WindowSubtitle: ViewModifier {
    let model: AppModel
    let statusBarShown: Bool

    func body(content: Content) -> some View {
        content.navigationSubtitle(model.windowSubtitle(statusBarShown: statusBarShown))
    }
}

/// Sizes the main window around the picture. The content view spans the
/// whole window, the toolbar drawn over its top (outside
/// contentLayoutRect); below the toolbar come the screen and, when shown,
/// the status bar (ScreenWithStatusBar). The screen keeps the picture's
/// aspect ratio. The self-test runs the same code.
enum WindowSizing {
    /// A resize of WindowSizing's own is under way (an animated one sends
    /// resize notifications before it ends); the window's resize handlers
    /// leave it alone.
    private(set) static var isSettingFrame = false

    /// The screen's width when the main window last changed size, for the
    /// next launch (nil: never saved). Kept by NP2A rather than left to
    /// window restoration, which once brought back the scene's default size
    /// (1.5x) instead of the size the window was quit at.
    static var savedScreenWidth: CGFloat? {
        get {
            let width = UserDefaults.standard.double(forKey: savedWidthKey)
            return width > 0 ? width : nil
        }
        set {
            if let newValue, newValue > 0 {
                UserDefaults.standard.set(Double(newValue), forKey: savedWidthKey)
            } else {
                UserDefaults.standard.removeObject(forKey: savedWidthKey)
            }
        }
    }

    private static let savedWidthKey = "MainWindowScreenWidth"

    /// The width of the window's screen area (its content's width).
    static func screenWidth(_ window: NSWindow) -> CGFloat {
        contentSize(window).width
    }

    /// The first window's zoom: Double Size where it fits the visible area,
    /// else Actual Size.
    static func initialZoom(picture: CGSize, chrome: CGFloat, frameChrome: CGFloat, visible: CGSize) -> Double {
        WindowPlacement.largestFactor([1, 2], content: picture,
                                      chrome: CGSize(width: 0, height: chrome + frameChrome), fitting: visible)
    }

    /// Moves the window to the middle of its screen's visible area.
    static func centre(_ window: NSWindow) {
        guard let visible = window.screen?.visibleFrame ?? NSScreen.main?.visibleFrame else { return }
        let placed = WindowPlacement.centred(window.frame, visible: visible)
        if placed.origin != window.frame.origin {
            window.setFrameOrigin(placed.origin)
        }
    }

    /// Height of the title bar and toolbar inside the content view.
    static func toolbarHeight(_ window: NSWindow) -> CGFloat {
        guard let contentView = window.contentView else { return 0 }
        return max(0, contentView.frame.height - window.contentLayoutRect.height)
    }

    /// Content height that is not screen: toolbar and status bar.
    static func chrome(_ window: NSWindow, statusBar: Bool) -> CGFloat {
        toolbarHeight(window) + (statusBar ? StatusBarMetrics.height : 0)
    }

    /// Keeps the screen area at the picture's aspect ratio while the person
    /// resizes the window. contentAspectRatio covers the whole content view,
    /// chrome included, so the ratio is exact only at the current width:
    /// call this after every resize, and fit(_:picture:chrome:) when a
    /// resize ends.
    static func constrain(_ window: NSWindow, picture: CGSize, chrome: CGFloat) {
        guard picture.width > 0, picture.height > 0 else { return }
        let width = max(contentSize(window).width, 1)
        window.contentAspectRatio = NSSize(width: picture.width, height: picture.height + chrome * picture.width / width)
        window.contentMinSize = NSSize(width: picture.width / 2, height: picture.height / 2 + chrome)
    }

    /// Resizes the window so that the screen shows the picture at factor
    /// times its size (0: as large as fits the screen).
    static func zoom(_ window: NSWindow, picture: CGSize, chrome: CGFloat, factor: Double, animate: Bool) {
        guard picture.width > 0, picture.height > 0 else { return }
        let screen: CGSize
        if factor > 0 {
            screen = CGSize(width: picture.width * factor, height: picture.height * factor)
        } else {
            let visible = window.screen?.visibleFrame.size ?? NSSize(width: 1280, height: 800)
            let available = NSSize(width: visible.width, height: visible.height - chrome - frameChrome(window))
            screen = ScreenGeometry.fit(picture, in: available).size
        }
        setContentSize(window, CGSize(width: screen.width, height: screen.height + chrome), animate: animate)
        constrain(window, picture: picture, chrome: chrome)
    }

    /// Gives the screen area exactly the picture's aspect ratio at the
    /// window's width, or, where that is too tall for the screen, the
    /// largest picture that fits.
    static func fit(_ window: NSWindow, picture: CGSize, chrome: CGFloat) {
        guard picture.width > 0, picture.height > 0 else { return }
        let content = contentSize(window)
        var screen = CGSize(width: content.width, height: content.width * picture.height / picture.width)
        if let visible = window.screen?.visibleFrame.size {
            let room = visible.height - chrome - frameChrome(window)
            if screen.height > room {
                screen = ScreenGeometry.fit(picture, in: CGSize(width: content.width, height: room)).size
            }
        }
        let target = CGSize(width: screen.width, height: screen.height + chrome)
        if abs(target.width - content.width) > 0.25 || abs(target.height - content.height) > 0.25 {
            setContentSize(window, target, animate: false)
        }
        constrain(window, picture: picture, chrome: chrome)
    }

    /// The status bar was shown or hidden: the window grows or shrinks by
    /// the bar's height so that the picture keeps its size (where the
    /// screen has no room for that, the picture shrinks to fit).
    static func statusBarChanged(_ window: NSWindow, shown: Bool, picture: CGSize) {
        let content = contentSize(window)
        let change = shown ? StatusBarMetrics.height : -StatusBarMetrics.height
        setContentSize(window, CGSize(width: content.width, height: content.height + change), animate: false)
        fit(window, picture: picture, chrome: chrome(window, statusBar: shown))
    }

    private static func contentSize(_ window: NSWindow) -> CGSize {
        window.contentRect(forFrameRect: window.frame).size
    }

    /// Window height outside the content view (none with a full-size
    /// content view).
    private static func frameChrome(_ window: NSWindow) -> CGFloat {
        window.frame.height - contentSize(window).height
    }

    /// Resizes the window's content, keeping the top left corner where it
    /// is, as far as the screen allows.
    private static func setContentSize(_ window: NSWindow, _ size: CGSize, animate: Bool) {
        let aspect = window.contentAspectRatio
        window.contentAspectRatio = .zero
        var frame = window.frameRect(forContentRect: NSRect(origin: .zero, size: size))
        frame.origin = NSPoint(x: window.frame.minX, y: window.frame.maxY - frame.height)
        if let visible = window.screen?.visibleFrame {
            frame.origin.x = min(max(frame.origin.x, visible.minX), max(visible.maxX - frame.width, visible.minX))
            frame.origin.y = min(max(frame.origin.y, visible.minY), visible.maxY - frame.height)
        }
        isSettingFrame = true
        window.setFrame(frame, display: true, animate: animate)
        isSettingFrame = false
        window.contentAspectRatio = aspect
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
