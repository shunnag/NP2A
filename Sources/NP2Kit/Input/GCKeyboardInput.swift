//
// GCKeyboardInput.swift: hardware keyboards through GameController.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import GameController

/// Feeds a KeyboardController from GCKeyboard, whose key codes are USB HID
/// usages. Meant for iPadOS, where there are no key-up events for every key
/// in the responder chain; the macOS app uses NSEvents instead.
@MainActor
public final class GCKeyboardInput {
    private let keyboard: KeyboardController
    private var observers: [any NSObjectProtocol] = []

    public init(keyboard: KeyboardController) {
        self.keyboard = keyboard
    }

    public func start() {
        let center = NotificationCenter.default
        observers.append(center.addObserver(forName: .GCKeyboardDidConnect, object: nil, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.attach() }
        })
        attach()
    }

    public func stop() {
        for observer in observers {
            NotificationCenter.default.removeObserver(observer)
        }
        observers.removeAll()
        GCKeyboard.coalesced?.keyboardInput?.keyChangedHandler = nil
        keyboard.releaseAll()
    }

    private func attach() {
        guard let input = GCKeyboard.coalesced?.keyboardInput else { return }
        input.keyChangedHandler = { [weak self] _, _, keyCode, pressed in
            let usage = UInt16(truncatingIfNeeded: keyCode.rawValue)
            MainActor.assumeIsolated {
                guard let self else { return }
                if usage == HIDUsage.capsLock {
                    if pressed { self.keyboard.setCapsLock(!self.keyboard.capsLock) }
                } else if pressed {
                    self.keyboard.keyDown(hidUsage: usage)
                } else {
                    self.keyboard.keyUp(hidUsage: usage)
                }
            }
        }
    }
}
