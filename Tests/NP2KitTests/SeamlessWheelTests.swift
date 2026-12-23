// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
import Testing
@testable import NP2Kit

@MainActor
struct SeamlessWheelTests {
    @Test func nativeScrollingHonorsMacDirectionWhileShortcutsStayPhysical() {
        for delta in [1.0, -1.0, -0.125, 4.5] {
            for action in WheelAction.allCases {
                #expect(action.scrollingDelta(delta, invertedFromDevice: false) == delta)
                let inverted = action == .seamlessWheel ? delta : -delta
                #expect(action.scrollingDelta(delta, invertedFromDevice: true) == inverted)
            }
        }
    }

    @Test func nativeWheelDoesNotMoveTheCaretOrMixActions() {
        let input = InputController()
        input.wheelAction = .seamlessWheel
        input.modifiedWheelAction = .volume
        input.seamlessMouse = true
        var guest = 0
        var volume = 0
        input.interactionHandler = { guest += 1 }
        input.wheelAdjustHandler = { action, steps in
            #expect(action == .volume)
            volume += steps
        }
        func scroll(_ points: Double, modified: Bool = false) {
            input.scrollWheel(delta: points, precise: true, modified: modified)
        }
        scroll(10) // Letterbox
        input.pointAtGuest((50, 32))
        scroll(8)
        scroll(3, modified: true)
        scroll(7, modified: true)
        scroll(4)
        input.leaveGuestImage()
        input.pointAtGuest((50, 32))
        scroll(6)
        #expect(guest == 0)
        #expect(volume == 1)
        scroll(4)
        scroll(-10)
        #expect(guest == 2)
        #expect(InputController.wheelKeys(.seamlessWheel, steps: 2).isEmpty)
        input.captureHandler = { _ in true }
        input.setMouseCaptured(true)
        scroll(30)
        input.focusLost()
        scroll(30)
        #expect(guest == 2)
        #expect(volume == 1)
    }
}
