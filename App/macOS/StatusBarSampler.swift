//
// StatusBarSampler.swift: the status bar's sampled readouts.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

/// The status bar's readouts of values that change up to once a frame
/// (drive lamps, speed) or are not observable (the keyboard locks). While
/// the bar is on screen, run(session:keyboard:) samples them at a fixed rate
/// and stores only changes, so that SwiftUI updates just the item whose shown
/// value changed, and at most at the sampling rate.
@MainActor
@Observable
final class StatusBarSampler {
    /// Access lamps of the floppy drives, bit n for drive n.
    private(set) var floppyLamps: UInt8 = 0
    private(set) var hardDiskLamp = false
    private(set) var cdLamp = false
    /// A MIDI port took a byte recently, or a synthesizer still sounds.
    private(set) var midiLamp = false
    /// Emulation speed in percent.
    private(set) var speedPercent = 0
    /// Emulated frames per host second, to a tenth.
    private(set) var framesPerSecond = 0.0
    private(set) var capsLock = false
    private(set) var kanaLock = false
    /// SHIFT, CTRL and GRPH latched by XSHIFT.
    private(set) var keyLocks: KeyboardLocks = []
    /// Samples taken, and the lamps seen lit (floppies: bit n for drive n),
    /// for the self-test.
    @ObservationIgnored private(set) var sampleCount = 0
    @ObservationIgnored private(set) var floppyLampsSeen: UInt8 = 0
    @ObservationIgnored private(set) var hardDiskLampSeen = false
    @ObservationIgnored private(set) var cdLampSeen = false
    @ObservationIgnored private(set) var midiLampSeen = false

    /// Lamps and locks are sampled 15 times a second. The core keeps a lamp
    /// lit for the frame of an access and the four after it (about 90 ms),
    /// so at normal speed no access is missed.
    static let interval: Duration = .milliseconds(66)
    /// Speed and frame rate: every eighth sample, about twice a second.
    static let numbersEvery = 8

    init(floppyLamps: UInt8 = 0, hardDiskLamp: Bool = false, cdLamp: Bool = false, midiLamp: Bool = false,
         speedPercent: Int = 0, framesPerSecond: Double = 0, capsLock: Bool = false, kanaLock: Bool = false,
         keyLocks: KeyboardLocks = []) {
        self.floppyLamps = floppyLamps
        self.hardDiskLamp = hardDiskLamp
        self.cdLamp = cdLamp
        self.midiLamp = midiLamp
        self.speedPercent = speedPercent
        self.framesPerSecond = framesPerSecond
        self.capsLock = capsLock
        self.kanaLock = kanaLock
        self.keyLocks = keyLocks
    }

    /// Samples until the task is cancelled.
    func run(session: EmulatorSession, keyboard: KeyboardController) async {
        while !Task.isCancelled {
            sampleLamps(session.driveStatus)
            if capsLock != keyboard.capsLock { capsLock = keyboard.capsLock }
            if kanaLock != keyboard.kanaLock { kanaLock = keyboard.kanaLock }
            let locks = session.isRunning ? EmulatorCore.keyboardLocks : []
            if keyLocks != locks { keyLocks = locks }
            if sampleCount % Self.numbersEvery == 0 {
                let percent = Int((session.speed * 100).rounded())
                let fps = (session.framesPerSecond * 10).rounded() / 10
                if speedPercent != percent { speedPercent = percent }
                if framesPerSecond != fps { framesPerSecond = fps }
            }
            sampleCount += 1
            do {
                try await Task.sleep(for: Self.interval, tolerance: .milliseconds(10))
            } catch {
                return
            }
        }
    }

    private func sampleLamps(_ status: DriveStatus) {
        var floppies: UInt8 = 0
        for drive in 0..<4 where status.floppyAccess(drive) {
            floppies |= 1 << UInt8(drive)
        }
        if floppyLamps != floppies { floppyLamps = floppies }
        floppyLampsSeen |= floppies
        // The core keeps hard disk and CD-ROM accesses apart.
        if hardDiskLamp != status.hardDiskAccess { hardDiskLamp = status.hardDiskAccess }
        if cdLamp != status.cdAccess { cdLamp = status.cdAccess }
        if status.hardDiskAccess { hardDiskLampSeen = true }
        if status.cdAccess { cdLampSeen = true }
        if midiLamp != status.midiActivity { midiLamp = status.midiActivity }
        if status.midiActivity { midiLampSeen = true }
    }

    func isOn(_ lamp: StatusLampSource) -> Bool {
        switch lamp {
        case .floppy(let drive): floppyLamps & (1 << UInt8(drive)) != 0
        case .hardDisk: hardDiskLamp
        case .cd: cdLamp
        case .midi: midiLamp
        case .capsLock: capsLock
        case .kanaLock: kanaLock
        }
    }
}

/// What a lamp shows.
enum StatusLampSource {
    case floppy(Int), hardDisk, cd, midi, capsLock, kanaLock

    var color: Color {
        switch self {
        case .floppy, .midi, .capsLock, .kanaLock: .green
        case .hardDisk, .cd: .orange
        }
    }
}
