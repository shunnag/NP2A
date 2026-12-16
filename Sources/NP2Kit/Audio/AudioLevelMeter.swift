//
// AudioLevelMeter.swift: peak and RMS of 16-bit audio, overall and in windows.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation

/// Measures interleaved 16-bit samples: the peak and the RMS level of
/// everything fed so far, and of consecutive windows (for example one per
/// 1000 emulated frames). Levels are relative to full scale (32768).
public struct AudioLevelMeter: Sendable {
    public struct Level: Sendable, Equatable {
        /// Largest absolute sample, 0...1.
        public var peak: Double
        /// Root mean square, 0...1.
        public var rms: Double
        /// Samples measured (all channels).
        public var samples: Int

        public init(peak: Double = 0, rms: Double = 0, samples: Int = 0) {
            self.peak = peak
            self.rms = rms
            self.samples = samples
        }

        /// The level in dBFS (-inf for silence).
        public static func decibels(_ value: Double) -> Double {
            value > 0 ? 20 * log10(value) : -.infinity
        }
    }

    public struct Window: Sendable, Equatable {
        public var index: Int
        public var level: Level
    }

    private struct Accumulator: Sendable {
        var peak: Int32 = 0
        var sumSquares: Double = 0
        var samples = 0

        mutating func add(_ sample: Int16) {
            let value = Int32(sample)
            let magnitude = value < 0 ? -value : value
            if magnitude > peak { peak = magnitude }
            sumSquares += Double(value) * Double(value)
            samples += 1
        }

        var level: Level {
            Level(peak: Double(peak) / 32768, rms: samples > 0 ? (sumSquares / Double(samples)).squareRoot() / 32768 : 0,
                  samples: samples)
        }
    }

    private var total = Accumulator()
    private var current = Accumulator()
    private var currentIndex: Int?
    public private(set) var windows: [Window] = []

    public init() {}

    /// Adds samples that belong to window index (indices must not decrease).
    public mutating func add<S: Sequence>(_ samples: S, window index: Int) where S.Element == Int16 {
        if let currentIndex, currentIndex != index {
            windows.append(Window(index: currentIndex, level: current.level))
            current = Accumulator()
        }
        currentIndex = index
        for sample in samples {
            total.add(sample)
            current.add(sample)
        }
    }

    /// The level of everything measured.
    public var overall: Level { total.level }

    /// Closed windows plus the one being filled.
    public var allWindows: [Window] {
        guard let currentIndex else { return windows }
        return windows + [Window(index: currentIndex, level: current.level)]
    }
}
