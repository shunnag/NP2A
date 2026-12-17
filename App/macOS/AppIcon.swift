//
// AppIcon.swift: the app's icons, and the Dock tile's icon while NP2A runs.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import NP2Kit
import SwiftUI

/// NP2A's three icons, the Icon Composer files in App/macOS (MachineIcon,
/// which also picks the one for a machine type). The asset catalog makes
/// Neko98-Ra43 the bundle's icon (CFBundleIconName: Finder, Launchpad, and
/// the Dock while NP2A is not running) and compiles Neko98-RA2 and
/// Neko98-DAU2 in as alternate app icons (ASSETCATALOG_COMPILER_APPICON_NAME
/// and ASSETCATALOG_COMPILER_ALTERNATE_APPICON_NAMES).
typealias AppIcon = MachineIcon

extension MachineIcon {
    /// The icon the bundle declares.
    static let bundleIcon = MachineIcon.ra43

    /// The asset catalog's rendition of the Icon Composer file. It is the
    /// default (light) icon style whatever the appearance: AppKit draws the
    /// dark, clear and tinted styles only of the bundle's own icon, so the
    /// Dock tile uses `image(dark:)`.
    var compiledImage: NSImage? {
        Bundle.main.image(forResource: rawValue)
    }

    /// The icon for the light or the dark appearance: the static artwork that
    /// the icon packages carry beside the Icon Composer file (Legacy/*.icns,
    /// data assets in Assets.xcassets/LegacyIcons), white cat or black cat,
    /// with hand-tuned 16 and 32 pixel sizes.
    func image(dark: Bool) -> NSImage? {
        guard let data = NSDataAsset(name: "LegacyIcons/\(rawValue)\(dark ? "-Dark" : "")")?.data else { return nil }
        return NSImage(data: data)
    }
}

/// The Dock tile's icon while NP2A runs (NSApplication.applicationIconImage).
/// The Dock goes back to the bundle's icon when the app quits.
///
/// The system draws the bundle's icon in the person's icon style (System
/// Settings > Appearance: Default, Dark, Clear or Tinted, each light, dark
/// or automatic), which is a setting of its own beside the light or dark
/// interface: with the default style, icons stay light in the dark
/// interface. An icon NP2A sets is a picture, which the system does not
/// restyle, so NP2A picks the light or dark artwork as the style would
/// (IconStyle.usesDarkArtwork); clear and tinted icons cannot be drawn from
/// it and take the light or dark artwork the same way.
@MainActor
final class DockIcon {
    static let shared = DockIcon()

    /// The icon the Dock tile shows.
    private(set) var icon = AppIcon.bundleIcon
    /// Whether the tile shows the dark artwork; nil while it shows the
    /// bundle's icon.
    private(set) var showsDarkArtwork: Bool?
    /// Debug builds' -NP2ADockIcon: the icon stays as given at launch.
    var isPinned = false
    /// The icon style as the global preference holds it (IconStyle.themeKey;
    /// nil for the default style). The self-test replaces it.
    var readIconStyle: () -> String? = { UserDefaults.standard.string(forKey: IconStyle.themeKey) }
    private var observation: NSKeyValueObservation?
    private var styleObserver: IconStyleObserver?
    private var notificationObservers: [any NSObjectProtocol] = []

    /// Shows `icon` on the Dock tile. The bundle's icon clears the tile's
    /// image, so the system draws the app's icon in the person's icon style;
    /// another icon is set as the light or dark artwork for that style, and
    /// changes with it.
    func show(_ icon: AppIcon) {
        guard !isPinned else { return }
        self.icon = icon
        guard icon != AppIcon.bundleIcon else {
            stopObserving()
            showsDarkArtwork = nil
            NSApp.applicationIconImage = nil
            return
        }
        startObserving()
        refresh()
    }

    /// Back to the bundle's icon.
    func reset() {
        show(AppIcon.bundleIcon)
    }

    /// Whether the icon style and `appearance` (the interface's, for the
    /// automatic styles) take the dark artwork.
    static func usesDarkArtwork(iconStyle: String?, appearance: NSAppearance) -> Bool {
        IconStyle.usesDarkArtwork(theme: iconStyle,
                                  interfaceIsDark: appearance.bestMatch(from: [.aqua, .darkAqua]) == .darkAqua)
    }

    /// Draws the tile again for the icon style and the appearance now.
    func refresh() {
        update(for: NSApp.effectiveAppearance)
    }

    /// The style can change in System Settings while NP2A runs: the
    /// interface's appearance (for the automatic styles), the preference
    /// itself (key-value observation of the defaults; whether the change of
    /// another process reaches it is not documented), the notification
    /// AppKit posts for it (its name is in AppKit but not in its headers),
    /// and, failing those, the next activation of NP2A.
    private func startObserving() {
        if observation == nil {
            observation = NSApp.observe(\.effectiveAppearance) { [weak self] _, _ in
                MainActor.assumeIsolated { self?.refresh() }
            }
        }
        if styleObserver == nil {
            styleObserver = IconStyleObserver { [weak self] in self?.refresh() }
        }
        if notificationObservers.isEmpty {
            let names: [(NotificationCenter, Notification.Name)] = [
                (NSWorkspace.shared.notificationCenter, Notification.Name("NSWorkspaceIconAppearanceConfigurationDidChangeNotification")),
                (NotificationCenter.default, NSApplication.didBecomeActiveNotification),
            ]
            for (center, name) in names {
                notificationObservers.append(center.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                    MainActor.assumeIsolated { self?.refresh() }
                })
            }
        }
    }

    private func stopObserving() {
        observation = nil
        styleObserver = nil
        for observer in notificationObservers {
            NSWorkspace.shared.notificationCenter.removeObserver(observer)
            NotificationCenter.default.removeObserver(observer)
        }
        notificationObservers = []
    }

    private func update(for appearance: NSAppearance) {
        guard icon != AppIcon.bundleIcon else { return }
        let dark = Self.usesDarkArtwork(iconStyle: readIconStyle(), appearance: appearance)
        guard let image = icon.image(dark: dark) else {
            // Without the artwork the tile shows the bundle's icon.
            showsDarkArtwork = nil
            NSApp.applicationIconImage = nil
            return
        }
        guard showsDarkArtwork != dark || NSApp.applicationIconImage == nil || lastShown != icon else { return }
        showsDarkArtwork = dark
        lastShown = icon
        NSApp.applicationIconImage = image
    }

    /// The icon last set on the tile (refresh() sets it again only when
    /// something changed).
    private var lastShown: AppIcon?
}

/// Calls back when the icon style preference changes (key-value
/// observation of UserDefaults.standard, which reads the global domain).
private final class IconStyleObserver: NSObject {
    nonisolated private let changed: @MainActor @Sendable () -> Void

    init(_ changed: @escaping @MainActor @Sendable () -> Void) {
        self.changed = changed
        super.init()
        UserDefaults.standard.addObserver(self, forKeyPath: IconStyle.themeKey, options: [.new], context: nil)
    }

    deinit {
        UserDefaults.standard.removeObserver(self, forKeyPath: IconStyle.themeKey)
    }

    nonisolated override func observeValue(forKeyPath keyPath: String?, of object: Any?,
                               change: [NSKeyValueChangeKey: Any]?, context: UnsafeMutableRawPointer?) {
        let changed = changed
        Task { @MainActor in changed() }
    }
}

#if DEBUG
/// The three icons: the asset catalog's rendition of each Icon Composer file
/// and the light and dark artwork the Dock tile uses, at 96 and 32 points.
private struct AppIconPreview: View {
    var body: some View {
        Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 12) {
            GridRow {
                Text(verbatim: "")
                Text(verbatim: "Icon Composer (catalog)")
                Text(verbatim: "Light")
                Text(verbatim: "Dark")
            }
            .font(.headline)
            ForEach(AppIcon.allCases, id: \.self) { icon in
                GridRow {
                    Text(verbatim: icon.rawValue)
                    sizes(icon.compiledImage)
                    sizes(icon.image(dark: false))
                    sizes(icon.image(dark: true))
                }
            }
        }
        .padding(20)
        .fixedSize()
    }

    private func sizes(_ image: NSImage?) -> some View {
        HStack(alignment: .bottom, spacing: 8) {
            if let image {
                Image(nsImage: image).resizable().frame(width: 96, height: 96)
                Image(nsImage: image).resizable().frame(width: 32, height: 32)
            } else {
                Text(verbatim: "missing").foregroundStyle(.red)
            }
        }
    }
}

#Preview("App Icons") {
    AppIconPreview()
}
#endif
