//
// ScreenView+UIKit.swift: the iOS screen view.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

#if canImport(UIKit) && !os(macOS)
import MetalKit
import SwiftUI
import UIKit

struct PlatformScreenView: UIViewRepresentable {
    let renderer: MetalScreenRenderer
    let input: InputController

    func makeUIView(context: Context) -> MTKView {
        let view = MTKView(frame: .zero, device: renderer.device)
        renderer.configure(view)
        // Hardware keyboards come through GameController (GCKeyboardInput).
        return view
    }

    func updateUIView(_ view: MTKView, context: Context) {
        if view.delegate !== renderer {
            renderer.configure(view)
        }
    }
}
#endif
