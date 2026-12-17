//
// AppIcon.swift: the app's icons, and the Dock tile's icon while NP2A runs.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AppKit
import SwiftUI

/// NP2A's three icons, the Icon Composer files in App/macOS. The asset
/// catalog makes Neko98-Ra43 the bundle's icon (CFBundleIconName: Finder,
/// Launchpad, and the Dock while NP2A is not running) and compiles
/// Neko98-RA2 and Neko98-DAU2 in as alternate app icons
/// (ASSETCATALOG_COMPILER_APPICON_NAME and
/// ASSETCATALOG_COMPILER_ALTERNATE_APPICON_NAMES).
enum AppIcon: String, CaseIterable {
    /// PC-9821Ra43: the PC-9821 mode, and the bundle's icon.
    case ra43 = "Neko98-Ra43"
    /// PC-9801RA2: the PC-9801 mode.
    case ra2 = "Neko98-RA2"
    /// PC-9801DA/U2: the PC-9801 mode with a newer machine's configuration.
    case dau2 = "Neko98-DAU2"

    /// The icon the bundle declares.
    static let bundleIcon = AppIcon.ra43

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
@MainActor
final class DockIcon {
    static let shared = DockIcon()

    /// The icon the Dock tile shows.
    private(set) var icon = AppIcon.bundleIcon
    /// Whether the tile shows the dark artwork; nil while it shows the
    /// bundle's icon.
    private(set) var showsDarkArtwork: Bool?
    private var observation: NSKeyValueObservation?

    /// Shows `icon` on the Dock tile. The bundle's icon clears the tile's
    /// image, so the system draws the app's icon in the person's icon style;
    /// another icon is set as the image for the app's light or dark
    /// appearance, and changes with it.
    func show(_ icon: AppIcon) {
        self.icon = icon
        guard icon != AppIcon.bundleIcon else {
            observation = nil
            showsDarkArtwork = nil
            NSApp.applicationIconImage = nil
            return
        }
        if observation == nil {
            observation = NSApp.observe(\.effectiveAppearance) { [weak self] application, _ in
                MainActor.assumeIsolated { self?.update(for: application.effectiveAppearance) }
            }
        }
        update(for: NSApp.effectiveAppearance)
    }

    /// Back to the bundle's icon.
    func reset() {
        show(AppIcon.bundleIcon)
    }

    /// Whether `appearance` takes the dark artwork.
    static func usesDarkArtwork(_ appearance: NSAppearance) -> Bool {
        appearance.bestMatch(from: [.aqua, .darkAqua]) == .darkAqua
    }

    private func update(for appearance: NSAppearance) {
        guard icon != AppIcon.bundleIcon else { return }
        let dark = Self.usesDarkArtwork(appearance)
        guard let image = icon.image(dark: dark) else {
            // Without the artwork the tile shows the bundle's icon.
            showsDarkArtwork = nil
            NSApp.applicationIconImage = nil
            return
        }
        showsDarkArtwork = dark
        NSApp.applicationIconImage = image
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
