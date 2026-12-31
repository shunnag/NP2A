//
// AudioOutput.swift: plays the emulator's audio through AVAudioEngine.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import AVFAudio
import Foundation
import NP2AudioRender

/// Audio output of the emulator.
///
/// An AVAudioSourceNode whose render callback (NP2AudioRender, in C: Swift
/// is not supported on the real-time audio thread) pulls the core's
/// lock-free queue, converts the 16-bit stereo samples to the engine's float
/// format and feeds the main mixer. The emulation thread keeps the queue
/// near `targetQueuedFrames` (FramePacer), which sets the latency. The
/// output follows device changes by restarting the engine when its
/// configuration changes. Volume and mute act on the main mixer.
@MainActor
public final class AudioOutput {
    public struct Options: Sendable, Equatable {
        /// Queue level the pacer aims for, in seconds. Together with the
        /// device's own buffer this gives about 50 to 80 ms of latency.
        public var targetLatency: Double = 0.05
        /// Excess beyond this (seconds) is skipped (after stalls, in no-wait).
        public var maxLatency: Double = 0.15
        public var volume: Float = 1
        public var isMuted = false
        public init(targetLatency: Double = 0.05, maxLatency: Double = 0.15, volume: Float = 1, isMuted: Bool = false) {
            self.targetLatency = targetLatency
            self.maxLatency = maxLatency
            self.volume = volume
            self.isMuted = isMuted
        }
    }

    public enum Failure: Error, Sendable {
        case unsupportedFormat
    }

    /// Statistics of the render callback.
    public struct Statistics: Sendable, Equatable {
        public var renderedFrames: UInt64
        public var pulledFrames: UInt64
        public var droppedFrames: UInt64
        public var underruns: UInt64
        /// Frames padded with silence in counted underruns, at the source sample rate.
        public var underrunFrames: UInt64 = 0
        /// Level of the emulator audio at the callback's output, before the
        /// volume and mute of the mixer: largest absolute sample (0...32768),
        /// sum of squared samples and sample count (both channels).
        public var peak: UInt32 = 0
        public var sumSquares: UInt64 = 0
        public var sampleCount: UInt64 = 0

        /// Peak level relative to full scale, 0...1.
        public var peakLevel: Double { Double(peak) / 32768 }
        /// RMS level relative to full scale, 0...1.
        public var rmsLevel: Double { Self.rms(sumSquares: sumSquares, samples: sampleCount) }

        /// RMS level (0...1) of a sum of squared 16-bit samples.
        public static func rms(sumSquares: UInt64, samples: UInt64) -> Double {
            samples > 0 ? (Double(sumSquares) / Double(samples)).squareRoot() / 32768 : 0
        }
    }

    public let sampleRate: Int
    public private(set) var options: Options
    public private(set) var isRunning = false
    /// Outputs started and not stopped yet, in the process (for tests).
    static private(set) var runningCount = 0
    /// Number of restarts after device or configuration changes.
    public private(set) var restartCount = 0

    private let engine = AVAudioEngine()
    private var sourceNode: AVAudioSourceNode?
    private var format: AVAudioFormat?
    private var configurationObserver: (any NSObjectProtocol)?

    public init(sampleRate: Int, options: Options = Options()) {
        self.sampleRate = sampleRate
        self.options = options
    }

    /// Queue level the emulation thread should keep, in frames.
    public var targetQueuedFrames: Int { Int(Double(sampleRate) * options.targetLatency) }

    public var volume: Float {
        get { options.volume }
        set {
            options.volume = min(max(newValue, 0), 1)
            applyVolume()
        }
    }

    public var isMuted: Bool {
        get { options.isMuted }
        set {
            options.isMuted = newValue
            applyVolume()
        }
    }

    // Transient playback state. Never copy it into the user's options,
    // even if the audio device or the core sample rate changes.
    var fastForwarding = false {
        didSet { applyVolume() }
    }

    /// Output latency reported by the device, in seconds (0 when stopped).
    public var deviceLatency: Double {
        guard isRunning else { return 0 }
        return engine.outputNode.presentationLatency
    }

    public var statistics: Statistics {
        let s = NP2AAudioRenderGetStats()
        return Statistics(renderedFrames: s.renderedFrames, pulledFrames: s.pulledFrames,
                          droppedFrames: s.droppedFrames, underruns: s.underruns, underrunFrames: s.underrunFrames,
                          peak: s.peak, sumSquares: s.sumSquares, sampleCount: s.sampleCount)
    }

    /// The largest absolute sample (0...32768) since the previous call:
    /// for levels per interval.
    public func takeIntervalPeak() -> UInt32 {
        NP2AAudioRenderTakeIntervalPeak()
    }

    public func start() throws {
        guard !isRunning else { return }
        guard sampleRate > 0,
              let format = AVAudioFormat(standardFormatWithSampleRate: Double(sampleRate), channels: 2) else {
            throw Failure.unsupportedFormat
        }
        let node = NP2AMakeAudioSourceNode(format)
        self.format = format
        sourceNode = node
        NP2AAudioRenderResetStats()
        let maxFrames = UInt32(Double(sampleRate) * options.maxLatency)
        NP2AAudioRenderSetLatencyLimit(maxFrames, UInt32(targetQueuedFrames))
        engine.attach(node)
        do {
            try engine.connectNode(node, to: engine.mainMixerNode, format: format)
            applyVolume()
            engine.prepare()
            try engine.start()
        } catch {
            engine.detach(node)
            sourceNode = nil
            throw error
        }
        isRunning = true
        Self.runningCount += 1
        configurationObserver = NotificationCenter.default.addObserver(
            forName: .AVAudioEngineConfigurationChange, object: engine, queue: .main
        ) { [weak self] _ in
            MainActor.assumeIsolated {
                self?.restartAfterConfigurationChange()
            }
        }
    }

    /// Stops the engine. Call before the core terminates.
    public func stop() {
        if let configurationObserver {
            NotificationCenter.default.removeObserver(configurationObserver)
        }
        configurationObserver = nil
        guard isRunning else { return }
        engine.stop()
        if let sourceNode {
            engine.detach(sourceNode)
        }
        sourceNode = nil
        isRunning = false
        Self.runningCount -= 1
    }

    private func applyVolume() {
        guard sourceNode != nil else { return }
        engine.mainMixerNode.outputVolume = options.isMuted || fastForwarding ? 0 : options.volume
    }

    /// The output device or its format changed: the engine has stopped and
    /// must be reconnected to the new hardware format.
    private func restartAfterConfigurationChange() {
        guard isRunning, let sourceNode, let format else { return }
        engine.stop()
        engine.disconnectNodeOutput(sourceNode)
        do {
            try engine.connectNode(sourceNode, to: engine.mainMixerNode, format: format)
            applyVolume()
            engine.prepare()
            try engine.start()
            restartCount += 1
        } catch {
            // No device right now; the next configuration change retries.
        }
    }
}
