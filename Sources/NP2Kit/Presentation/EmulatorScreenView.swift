//
// EmulatorScreenView.swift: the emulated screen as a SwiftUI view.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import SwiftUI

/// Shows the emulated screen through a MetalScreenRenderer and feeds
/// keyboard and mouse events to an InputController. The platform view
/// behind it lives in ScreenView+AppKit.swift (macOS) and
/// ScreenView+UIKit.swift (iOS).
public struct EmulatorScreenView: View {
    let renderer: MetalScreenRenderer
    let input: InputController
    let accessibilityName: String

    /// accessibilityName: the picture's name for assistive apps (an image
    /// element; the app passes it localized).
    public init(renderer: MetalScreenRenderer, input: InputController, accessibilityName: String = "PC-98 screen") {
        self.renderer = renderer
        self.input = input
        self.accessibilityName = accessibilityName
    }

    public var body: some View {
        PlatformScreenView(renderer: renderer, input: input, accessibilityName: accessibilityName)
    }
}
