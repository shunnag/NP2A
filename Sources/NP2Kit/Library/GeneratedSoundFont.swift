//
// GeneratedSoundFont.swift: a tiny SoundFont made in code, for the app's
// self-test (the app ships no SoundFont and links no test support).
//
// Adapted from NeiroKit's NeiroTestSupport (TestSoundFont.swift, MIT).
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation

/// A SoundFont 2 file of one looped sine wave, for self-tests: bank 0
/// program 0 plays note 69 at 440 Hz, program 1 an octave higher, and bank
/// 128 program 0 is a kit of the same sine. Peak level half of full scale.
/// It is not an instrument set: just enough for the synthesizer to sound.
public enum GeneratedSoundFont {
    /// The file's bytes, with name as the bank's title (printable ASCII).
    public static func data(name: String = "NP2A Self-Test") -> Data {
        var info = Data("INFO".utf8)
        info.chunk("ifil", Data([2, 0, 4, 0]))
        info.chunk("isng", Data("EMU8000\0".utf8))
        var title = Data(name.unicodeScalars.filter { (0x20...0x7e).contains($0.value) }.prefix(250).map { UInt8($0.value) })
        if title.isEmpty { title = Data("NP2A".utf8) }
        title.append(0)
        if !title.count.isMultiple(of: 2) { title.append(0) }
        info.chunk("INAM", title)

        // 400 samples: four periods of 100, looped over the middle two.
        var pcm = Data()
        for i in 0..<400 {
            pcm.word(Int((sin(2 * Double.pi * Double(i % 100) / 100) * 16_384).rounded()))
        }
        pcm.append(Data(count: 46 * 2))  // the guard samples SF2 asks for
        var sdta = Data("sdta".utf8)
        sdta.chunk("smpl", pcm)

        var presets = Data(), bags = Data(), generators = Data()
        for (presetName, bank, program, octaves) in [("Sine", 0, 0, 0), ("Octave", 0, 1, 1), ("Kit", 128, 0, 0)] {
            presets.nameField(presetName)
            presets.words(program, bank, bags.count / 4)
            presets.append(Data(count: 12))
            bags.words(generators.count / 4, 0)
            if octaves != 0 { generators.words(51, octaves * 12) }  // coarseTune
            generators.words(41, 0)  // instrument 0
        }
        presets.nameField("EOP")
        presets.words(0, 0, bags.count / 4)
        presets.append(Data(count: 12))
        bags.words(generators.count / 4, 0)
        generators.words(0, 0)

        var instruments = Data(), zones = Data(), settings = Data()
        instruments.nameField("Oscillator")
        instruments.word(0)
        instruments.nameField("EOI")
        instruments.word(1)
        // Instant attack, hold and decay, a short release, a looped sample 0.
        settings.words(33, -32768, 34, -32768, 35, -32768, 38, -7200, 54, 1, 53, 0)
        zones.words(0, 0, settings.count / 4, 0)
        settings.words(0, 0)

        var samples = Data()
        samples.nameField("A4")
        for value: UInt32 in [0, 400, 100, 300, 44_000] { samples.dword(value) }
        samples.append(contentsOf: [69, 0])
        samples.words(0, 1)
        samples.nameField("EOS")
        samples.append(Data(count: 26))

        var pdta = Data("pdta".utf8)
        pdta.chunk("phdr", presets)
        pdta.chunk("pbag", bags)
        pdta.chunk("pmod", Data(count: 10))
        pdta.chunk("pgen", generators)
        pdta.chunk("inst", instruments)
        pdta.chunk("ibag", zones)
        pdta.chunk("imod", Data(count: 10))
        pdta.chunk("igen", settings)
        pdta.chunk("shdr", samples)
        var body = Data("sfbk".utf8)
        for list in [info, sdta, pdta] { body.chunk("LIST", list) }
        var file = Data()
        file.chunk("RIFF", body)
        return file
    }
}

private extension Data {
    mutating func word(_ n: Int) {
        Swift.withUnsafeBytes(of: UInt16(truncatingIfNeeded: n).littleEndian) { append(contentsOf: $0) }
    }

    mutating func words(_ values: Int...) {
        for value in values { word(value) }
    }

    mutating func dword(_ n: UInt32) {
        Swift.withUnsafeBytes(of: n.littleEndian) { append(contentsOf: $0) }
    }

    /// A 20-byte name field.
    mutating func nameField(_ name: String) {
        var bytes = Array(name.utf8.prefix(19))
        bytes += [UInt8](repeating: 0, count: 20 - bytes.count)
        append(contentsOf: bytes)
    }

    /// A RIFF chunk: id, size, data, and a pad byte to an even size.
    mutating func chunk(_ id: String, _ data: Data) {
        append(contentsOf: Array(id.utf8))
        dword(UInt32(data.count))
        append(data)
        if !data.count.isMultiple(of: 2) { append(0) }
    }
}
