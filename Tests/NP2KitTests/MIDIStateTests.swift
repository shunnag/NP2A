//
// MIDIStateTests.swift: the MIDI ports in state files (np2a_midi.c,
// COMMSG_GETFLAG and COMMSG_SETFLAG) and the two-phase SoundFont load
// (np2a_soundfont_open, np2a_midi_install_soundfont), with NeiroKit's
// generated test SoundFont (NeiroTestSupport).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

private typealias AudioRateTests = BootTests.AudioRateTests

extension BootTests.MIDITests {
    /// Program 1 of the test bank (an octave up: 880 Hz at note 69), then
    /// note 69: a held note the state must bring back.
    static let octaveNote: [UInt8] = [0xc0, 0x01, 0x90, a4Note, 0x64]

    /// The records of a state file by name, with their sizes. Upstream's
    /// state files (statsave.c) start with a 48-byte header; each record has
    /// a 16-byte header (10-byte name, version, size) and its data padded to
    /// 16 bytes.
    static func stateRecords(_ url: URL) throws -> [String: (offset: Int, size: Int)] {
        let data = try Data(contentsOf: url)
        var records: [String: (offset: Int, size: Int)] = [:]
        var position = data.startIndex + 48
        while position + 16 <= data.endIndex {
            let size = data[(position + 12)..<(position + 16)].reversed().reduce(0) { $0 << 8 | Int($1) }
            let name = String(decoding: data[position..<(position + 10)].prefix { $0 != 0 }, as: UTF8.self)
            records[name] = (position + 16, size)
            position += 16 + ((size + 15) & ~15)
        }
        return records
    }

    static func level(_ core: EmulatorCore, frames: Int = 10) -> (peak: Int, hz: Double?) {
        let capture = AudioRateTests.capture(core, frames: frames)
        return (peak(capture, fromFrame: 2), capture.frequency(from: 2, to: frames - 1))
    }

    static func isA5(_ hz: Double?) -> Bool {
        hz.map { near($0, 2 * a4Frequency, within: 0.02) } == true
    }

    /// NeiroKit 0.9 writes a longer snapshot for XGlite. The core must
    /// query its size for each save, and carry it across a live bank change.
    @Test(arguments: CoreKind.allCases) func xgLiteSnapshots(kind: CoreKind) throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let a = try Self.soundFont(in: base, name: "Bank A")
        let b = try Self.soundFont(in: base, name: "Bank B")
        let core = try Self.core(base: base, soundFont: a, kind: kind)
        let normal = try core.debugMIDIState().units[0].sectionBytes
        for profile in [8, 9] {
            try core.setSetting("mpu98mod", to: String(profile))
            try Self.send(core, Self.octaveNote)
            let size = try core.debugMIDIState().units[0].sectionBytes
            #expect(size > normal)
            let state = base.appending(path: "xglite.s0")
            try core.saveState(to: state)
            #expect(try Self.stateRecords(state)["CMMPU98"]?.size == size)
            try core.setSetting("sf2_file", to: (profile == 8 ? b : a).path)
            #expect(try core.debugMIDI().units[0].parts[0].program == 1)
            try Self.send(core, [0x80, Self.a4Note, 0, 0xc0, 0])
            try core.loadState(from: state)
            let restored = try core.debugMIDIState().units[0]
            #expect(restored.restore == .otherSoundFont && restored.restruck == 1)
            #expect(try core.debugMIDI().units[0].profile == profile)
            #expect(Self.isA5(Self.level(core).hz))
        }
    }

    /// These edits change the size of NeiroKit's snapshot without changing
    /// the profile. Preserve the extra data through both a live bank change
    /// and a state load after the guest has cleared the edit.
    private static func checkSnapshotEdit(kind: CoreKind, profile: String, edit: [UInt8], clear: [UInt8]) throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let a = try soundFont(in: base, name: "Bank A")
        let b = try soundFont(in: base, name: "Bank B")
        let core = try Self.core(base: base, soundFont: a, settings: [("mpu98mod", profile)], kind: kind)
        let original = try core.debugMIDIState().units[0].sectionBytes
        try send(core, edit)
        let edited = try core.debugMIDIState().units[0].sectionBytes
        try #require(edited > original)
        let state = base.appending(path: "midi-edit.s0")
        try core.saveState(to: state)
        #expect(try stateRecords(state)["CMMPU98"]?.size == edited)
        try core.setSetting("sf2_file", to: b.path)
        #expect(try core.debugMIDIState().units[0].sectionBytes == edited)
        try send(core, clear)
        #expect(try core.debugMIDIState().units[0].sectionBytes == original)
        try core.loadState(from: state)
        let restored = try core.debugMIDIState().units[0]
        #expect(restored.restore == .otherSoundFont && restored.sectionBytes == edited)
    }

    @Test(arguments: CoreKind.allCases) func xgDrumEditAcrossBankAndState(kind: CoreKind) throws {
        // XG Drum Setup 1, snare (key 38), Receive Note Off on, then reset the setup.
        try Self.checkSnapshotEdit(kind: kind, profile: "6",
            edit:  [0xf0, 0x43, 0x10, 0x4c, 0x30, 38, 9, 1, 0xf7],
            clear: [0xf0, 0x43, 0x10, 0x4c, 0, 0, 0x7d, 0, 0xf7])
    }

    @Test(arguments: CoreKind.allCases) func xgPartEQAcrossBankAndState(kind: CoreKind) throws {
        // XG part 1, bass frequency, then its default.
        try Self.checkSnapshotEdit(kind: kind, profile: "6",
            edit:  [0xf0, 0x43, 0x10, 0x4c, 8, 0, 0x76, 40, 0xf7],
            clear: [0xf0, 0x43, 0x10, 0x4c, 8, 0, 0x76, 12, 0xf7])
    }

    @Test(arguments: CoreKind.allCases) func vlKeyScalingAcrossBankAndState(kind: CoreKind) throws {
        // Native VL 09 00 17 in full XG. Only a non-default setting adds
        // the optional level/filter key scaling record to the snapshot.
        try Self.checkSnapshotEdit(kind: kind, profile: "6",
            edit:  [0xf0, 0x43, 0x10, 0x57, 9, 0, 0x17, 48, 80, 72, 44, 0xf7],
            clear: [0xf0, 0x43, 0x10, 0x57, 9, 0, 0x17, 60, 64, 60, 64, 0xf7])
    }

    @Test(arguments: CoreKind.allCases) func sgPartAssignmentAcrossBankAndState(kind: CoreKind) throws {
        // An explicit SG assignment (even all slots off) differs from
        // the implicit routing restored by XG System On.
        for part: UInt8 in [15, 127] {
            try Self.checkSnapshotEdit(kind: kind, profile: "6",
                edit:  [0xf0, 0x43, 0x10, 0x4c, 0x70, 1, 7, part, 0xf7],
                clear: [0xf0, 0x43, 0x10, 0x4c, 0, 0, 0x7e, 0, 0xf7])
        }
    }

    @Test(arguments: CoreKind.allCases) func gsReverbFilterAcrossBankAndState(kind: CoreKind) throws {
        // SC-88Pro, reverb pre-filter 6, then off. The last data byte is the GS checksum.
        try Self.checkSnapshotEdit(kind: kind, profile: "5",
            edit:  [0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 1, 0x32, 6, 7, 0xf7],
            clear: [0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 1, 0x32, 0, 13, 0xf7])
    }

    /// 11: a held note on program 1 goes on after a state load, at its
    /// pitch, after the guest let it go and chose program 0; the port's
    /// running status is back too (the guest's next data bytes carry on).
    @Test(arguments: CoreKind.allCases) func stateLoadContinuesTheMusic(kind: CoreKind) throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let core = try Self.core(base: base, soundFont: Self.soundFont(in: base), kind: kind)
        try Self.send(core, Self.octaveNote)
        let playing = Self.level(core)
        #expect(playing.peak > 0 && Self.isA5(playing.hz), "\(playing)")
        var state = try core.debugMIDIState().units[0]
        #expect(state.heldKeys == 1 && state.runningStatus == 0x90)

        let url = base.appending(path: "midi.s0")
        try core.saveState(to: url)
        let section = try Self.stateRecords(url)["CMMPU98"]
        #expect(section != nil && section?.size == state.sectionBytes, "\(String(describing: section))")
        #expect(state.sectionBytes > 528)

        // The guest moves on: the note ends, program 0.
        try Self.send(core, [0x80, Self.a4Note, 0x00, 0xc0, 0x00])
        _ = AudioRateTests.capture(core, frames: 5)
        #expect(try core.midiStatus().activeVoices == 0)

        try core.loadState(from: url)
        state = try core.debugMIDIState().units[0]
        #expect(state.restore == .sameSoundFont && state.restruck == 1 && state.heldKeys == 1)
        #expect(try core.debugMIDI().units[0].parts[0].program == 1)
        #expect(try core.midiStatus().activeVoices >= 1)
        let resumed = Self.level(core)
        #expect(resumed.peak > 0 && Self.isA5(resumed.hz), "\(resumed)")
        #expect(Self.near(Double(resumed.peak), Double(playing.peak), within: 0.05), "\(resumed.peak) vs \(playing.peak)")

        // Running status 90h: the next two data bytes are a note off.
        try Self.send(core, [Self.a4Note, 0x00])
        _ = AudioRateTests.capture(core, frames: 5)
        #expect(try core.midiStatus().activeVoices == 0)
        #expect(try core.debugMIDIState().units[0].heldKeys == 0)
        // And on, without a status byte: a note at program 1.
        try Self.send(core, [Self.a4Note, 0x64])
        #expect(Self.isA5(Self.level(core).hz))
    }

    /// 11b: a key that the hold pedal keeps sounding is struck again and
    /// stays held by the restored pedal; drum parts are not struck again.
    @Test func pedalAndDrumsAcrossStateLoad() throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let core = try Self.core(base: base, soundFont: Self.soundFont(in: base))
        // Pedal down, note on and off on channel 1; a drum hit on channel 10.
        try Self.send(core, [0xb0, 0x40, 0x7f, 0x90, Self.a4Note, 0x64, 0x80, Self.a4Note, 0x00,
                             0x99, Self.a4Note, 0x64])
        _ = AudioRateTests.capture(core, frames: 3)
        var state = try core.debugMIDIState().units[0]
        #expect(state.heldKeys == 2 && state.sustain == 1)
        let url = base.appending(path: "pedal.s0")
        try core.saveState(to: url)
        try Self.send(core, [0xb0, 0x40, 0x00, 0x89, Self.a4Note, 0x00])
        _ = AudioRateTests.capture(core, frames: 5)

        try core.loadState(from: url)
        state = try core.debugMIDIState().units[0]
        #expect(state.restore == .sameSoundFont && state.restruck == 1 && state.sustain == 1)
        _ = AudioRateTests.capture(core, frames: 5)
        // The pedal holds the key struck again, and nothing else sounds.
        #expect(try core.midiStatus().activeVoices == 1)
        try Self.send(core, [0xb0, 0x40, 0x00])
        _ = AudioRateTests.capture(core, frames: 5)
        #expect(try core.midiStatus().activeVoices == 0)
        #expect(try core.debugMIDIState().units[0].heldKeys == 1)  // the drum key: no note off came
    }

    /// 11c: a SysEx message in progress at the save stays in progress after
    /// the load, and nothing is struck in the middle of it.
    @Test func sysExInProgressAcrossStateLoad() throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let core = try Self.core(base: base, soundFont: Self.soundFont(in: base))
        try Self.send(core, Self.octaveNote + [0xf0, 0x41])
        let url = base.appending(path: "sysex.s0")
        try core.saveState(to: url)
        try core.loadState(from: url)
        let state = try core.debugMIDIState().units[0]
        #expect(state.restore == .sameSoundFont && state.inSysEx && state.restruck == 0)
        #expect(try core.midiStatus().activeVoices == 0)
    }

    /// 12: a mode message clears the keys the port counts (the parts are
    /// initialised); a state saved after it brings back the mode's setup.
    @Test func modeMessageClearsTheKeys() throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let core = try Self.core(base: base, soundFont: Self.soundFont(in: base))
        try Self.send(core, Self.octaveNote)
        #expect(try core.debugMIDIState().units[0].heldKeys == 1)
        // GS reset.
        try Self.send(core, [0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0x41, 0xf7])
        #expect(try core.debugMIDIState().units[0].heldKeys == 0)
        try Self.send(core, [0xb0, 0x00, 0x00, 0xc0, 0x01])
        let before = try core.debugMIDI().units[0].parts[0]
        let url = base.appending(path: "gs.s0")
        try core.saveState(to: url)
        core.reset()
        _ = AudioRateTests.capture(core, frames: Self.settle)
        try core.loadState(from: url)
        #expect(try core.debugMIDI().units[0].parts[0] == before)
    }

    /// 13: a state saved without a SoundFont has no MIDI sections.
    /// Loading it silences the synth and resets running status.
    @Test(arguments: CoreKind.allCases) func stateWithoutMIDISection(kind: CoreKind) throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let core = try Self.core(base: base, soundFont: nil, kind: kind)
        let url = base.appending(path: "plain.s0")
        try core.saveState(to: url)
        let records = try Self.stateRecords(url)
        #expect(records["CMMPU98"] == nil && records["CMSMPUA"] == nil && records["CMSMPUB"] == nil)
        #expect(records["MPU98II"] != nil)

        try core.setSetting("sf2_file", to: Self.soundFont(in: base).path)
        try Self.send(core, Self.octaveNote)
        #expect(Self.level(core).peak > 0)
        try core.loadState(from: url)
        let state = try core.debugMIDIState().units[0]
        #expect(state.restore == .none && state.runningStatus == 0 && state.heldKeys == 0)
        #expect(try core.debugMIDI().units[0].parts[0].program == 0)
        #expect(try core.midiStatus().activeVoices == 0)
        // Data bytes without a status byte play nothing.
        try Self.send(core, [Self.a4Note, 0x64])
        #expect(Self.level(core).peak == 0)
    }

    /// 13b: a state with MIDI sections loads in a session with no
    /// SoundFont. The section waits: a save keeps it, and choosing a
    /// SoundFont restores it; a byte from the guest drops it.
    @Test(arguments: CoreKind.allCases) func stateLoadsWithoutSoundFont(kind: CoreKind) throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let font = try Self.soundFont(in: base)
        let core = try Self.core(base: base, soundFont: font, kind: kind)
        try Self.send(core, Self.octaveNote)
        _ = AudioRateTests.capture(core, frames: 3)
        let url = base.appending(path: "midi.s0")
        try core.saveState(to: url)
        let size = try #require(try Self.stateRecords(url)["CMMPU98"]).size

        try core.setSetting("sf2_file", to: "")
        try core.loadState(from: url)
        var state = try core.debugMIDIState().units[0]
        #expect(state.restore == .pending && state.pending && state.sectionBytes == size)
        #expect(try core.midiStatus().soundFont == .none)
        let again = base.appending(path: "again.s0")
        try core.saveState(to: again)
        #expect(try Self.stateRecords(again)["CMMPU98"]?.size == size)

        try core.setSetting("sf2_file", to: font.path)
        state = try core.debugMIDIState().units[0]
        #expect(state.restore == .sameSoundFont && !state.pending && state.restruck == 1)
        #expect(Self.isA5(Self.level(core).hz))

        // After the machine ran, the setup comes back, not the keys.
        try core.setSetting("sf2_file", to: "")
        try core.loadState(from: again)
        core.run(frames: 5)
        #expect(try core.debugMIDIState().units[0].pending)
        try core.setSetting("sf2_file", to: font.path)
        state = try core.debugMIDIState().units[0]
        #expect(state.restore == .sameSoundFont && state.restruck == 0 && state.heldKeys == 0)
        #expect(try core.debugMIDI().units[0].parts[0].program == 1)
        #expect(try core.midiStatus().activeVoices == 0)

        // A MIDI panic and a module change drop it.
        try core.setSetting("sf2_file", to: "")
        try core.loadState(from: again)
        try core.midiPanic()
        #expect(try core.debugMIDIState().units[0].pending == false)
        try core.loadState(from: again)
        try core.setSetting("mpu98mod", to: "1")
        state = try core.debugMIDIState().units[0]
        #expect(!state.pending && state.restore == .none)
        try core.setSetting("sf2_file", to: font.path)
        #expect(try core.debugMIDI().units[0].parts[0].program == 0)
    }

    /// 13c: another SoundFont chosen since the save: the state is restored
    /// against it (its presets answer the programs), and said so; the
    /// module setting of the session stays.
    @Test func stateWithAnotherSoundFont() throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let a = try Self.soundFont(in: base, name: "Bank A")
        let b = try Self.soundFont(in: base, name: "Bank B")
        let core = try Self.core(base: base, soundFont: a)
        try Self.send(core, Self.octaveNote)
        let url = base.appending(path: "a.s0")
        try core.saveState(to: url)

        try core.setSetting("sf2_file", to: b.path)
        try core.setSetting("mpu98mod", to: "1")
        try core.loadState(from: url)
        let state = try core.debugMIDIState().units[0]
        #expect(state.restore == .otherSoundFont && state.restruck == 1)
        #expect(try core.midiStatus().name == "Bank B")
        let unit = try core.debugMIDI().units[0]
        #expect(unit.profile == 1 && unit.parts[0].program == 1 && unit.parts[0].hasPreset)
        #expect(Self.isA5(Self.level(core).hz))
    }

    /// 13d: a section the port does not take (here: its magic number
    /// damaged) changes nothing; the load succeeds.
    @Test func damagedSectionIsIgnored() throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let core = try Self.core(base: base, soundFont: Self.soundFont(in: base))
        try Self.send(core, Self.octaveNote)
        let url = base.appending(path: "midi.s0")
        try core.saveState(to: url)
        let section = try #require(try Self.stateRecords(url)["CMMPU98"])
        var data = try Data(contentsOf: url)
        data[section.offset + 16] ^= 0xff  // after the 16-byte _COMFLAG
        let damaged = base.appending(path: "damaged.s0")
        try data.write(to: damaged)
        try core.loadState(from: damaged)
        #expect(try core.debugMIDIState().units[0].restore == .rejected)
        #expect(try core.debugMIDI().units[0].parts[0].program == 0)
        core.run(frames: 5)
    }

    /// 14: a SoundFont chosen while a note sounds takes over the tune: the
    /// program and the note go on with the new bank. Then no SoundFont:
    /// the port disconnects.
    @Test func liveSwapCarriesTheTune() throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let core = try Self.core(base: base, soundFont: Self.soundFont(in: base, name: "Bank A"))
        try Self.send(core, Self.octaveNote)
        _ = AudioRateTests.capture(core, frames: 3)
        try core.setSetting("sf2_file", to: Self.soundFont(in: base, name: "Bank B").path)
        let status = try core.midiStatus()
        #expect(status.name == "Bank B" && status.synths == [.mpu98II] && status.activeVoices == 1)
        #expect(try core.debugMIDI().units[0].parts[0].program == 1)
        #expect(Self.isA5(Self.level(core).hz))
        try core.setSetting("sf2_file", to: "")
        #expect(try core.midiStatus().ports.isEmpty)
        #expect(Self.level(core).peak == 0)
    }

    /// 15: the two-phase load. Opening touches no machine (it works with
    /// no core at all, on another thread); installing takes the handle and
    /// carries the tune; a handle of an unusable or missing file fails to
    /// install and leaves the SoundFont playing; nil removes it.
    @Test(arguments: CoreKind.allCases) func twoPhaseLoad(kind: CoreKind) async throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let a = try Self.soundFont(in: base, name: "Bank A")
        let b = try Self.soundFont(in: base, name: "Bank B")
        let bad = base.appending(path: "bad.sf2")
        try Data("not a SoundFont".utf8).write(to: bad)

        // No core runs yet.
        let early = try EmulatorCore.openSoundFont(at: a, kind: kind)
        #expect(early.info.state == .loaded && early.info.name == "Bank A" && early.info.presetCount == 3)
        early.close()
        #expect(!early.isOpen)

        let core = try Self.core(base: base, soundFont: a, kind: kind)
        try Self.send(core, Self.octaveNote)
        _ = AudioRateTests.capture(core, frames: 3)
        let handle = try await Task.detached { try EmulatorCore.openSoundFont(at: b, kind: kind) }.value
        let size = try FileManager.default.attributesOfItem(atPath: b.path)[.size] as? Int
        #expect(handle.info.state == .loaded && handle.info.name == "Bank B")
        #expect(Int(handle.info.fileSize) == size)
        var status = try core.installSoundFont(handle)
        #expect(!handle.isOpen)
        #expect(status.soundFont == .loaded && status.name == "Bank B" && status.activeVoices == 1)
        #expect(core.setting("sf2_file") == b.path)
        #expect(try core.debugMIDI().units[0].parts[0].program == 1)
        #expect(Self.isA5(Self.level(core).hz))

        for (url, state) in [(bad, MIDIStatus.SoundFontState.unusable),
                             (base.appending(path: "missing.sf2"), .notFound)] {
            let failing = try EmulatorCore.openSoundFont(at: url, kind: kind)
            #expect(failing.info.state == state && !failing.info.detail.isEmpty)
            #expect(throws: SoundFontError.self) { try core.installSoundFont(failing) }
            #expect(!failing.isOpen)
            status = try core.midiStatus()
            #expect(status.name == "Bank B" && status.soundFont == .loaded && status.activeVoices == 1, "\(url.lastPathComponent)")
            #expect(core.setting("sf2_file") == b.path)
        }
        #expect(Self.isA5(Self.level(core).hz))

        // A handle is installed once, in its own core only.
        let other = try EmulatorCore.openSoundFont(at: a, kind: kind == .pc9821 ? .pc9801 : .pc9821)
        #expect(throws: EmulatorError.invalidArgument) { try core.installSoundFont(other) }
        #expect(!other.isOpen)
        #expect(throws: EmulatorError.invalidArgument) { try core.installSoundFont(handle) }

        status = try core.installSoundFont(nil)
        #expect(status.soundFont == .none && status.ports.isEmpty && status.synths.isEmpty)
        #expect(core.setting("sf2_file") == "")
        #expect(Self.level(core).peak == 0)
    }

    /// 15b: the SoundFont of the configuration is in place before anything
    /// runs, so a state loaded at once (the app's resume) restores into it
    /// rather than waiting.
    @Test(arguments: CoreKind.allCases) func configurationSoundFontBeforeResume(kind: CoreKind) throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let font = try Self.soundFont(in: base)
        let url = base.appending(path: "resume.s0")
        do {
            let core = try Self.core(base: base, soundFont: font, kind: kind)
            try Self.send(core, Self.octaveNote)
            _ = AudioRateTests.capture(core, frames: 3)
            try core.saveState(to: url)
        }
        var configuration = AudioRateTests.configuration(base: base, rate: 44_100)
        configuration.soundFont = font.path
        do {
            let core = try EmulatorCore(configuration: configuration, kind: kind)
            #expect(try core.midiStatus().soundFont == .loaded)
            try core.loadState(from: url)
            let state = try core.debugMIDIState().units[0]
            #expect(state.restore == .sameSoundFont && state.restruck == 1)
            #expect(Self.isA5(Self.level(core).hz))
            try core.saveSettings()
        }
        // nil keeps np2a.ini's SoundFont; "" is none, whatever np2a.ini says.
        configuration.loadSettings = true
        configuration.soundFont = nil
        do {
            let core = try EmulatorCore(configuration: configuration, kind: kind)
            #expect(core.setting("sf2_file") == font.path)
            #expect(try core.midiStatus().soundFont == .loaded)
        }
        configuration.soundFont = ""
        let core = try EmulatorCore(configuration: configuration, kind: kind)
        #expect(core.setting("sf2_file") == "")
        #expect(try core.midiStatus().soundFont == .none)
    }

    /// An editor rewriting the file in place must not change the samples
    /// being played. A failed reload must leave the original bank usable.
    @Test(arguments: CoreKind.allCases) func soundFontSurvivesFileChanges(kind: CoreKind) throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let url = base.appending(path: "edited.sf2")
        let bank = GeneratedSoundFont.data(name: "Original")
        try bank.write(to: url)
        let core = try Self.core(base: base, soundFont: url, kind: kind)
        let editor = try FileHandle(forWritingTo: url)
        defer { try? editor.close() }
        try editor.write(contentsOf: Data(count: bank.count))
        try editor.synchronize()
        try Self.send(core, Self.noteOn)
        #expect(Self.isA4(Self.level(core).hz))
        try editor.truncate(atOffset: 0)
        let replacement = try EmulatorCore.openSoundFont(at: url, kind: kind)
        #expect(throws: SoundFontError.self) { try core.installSoundFont(replacement) }
        #expect(try core.midiStatus().name == "Original")
        #expect(Self.isA4(Self.level(core).hz))
    }

    /// The app's own generated SoundFont (the self-test's) loads and
    /// plays both programs at their pitches.
    @Test func generatedSoundFontPlays() throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let url = base.appending(path: "generated.sf2")
        try GeneratedSoundFont.data(name: "Generated").write(to: url)
        let core = try Self.core(base: base, soundFont: url)
        let status = try core.midiStatus()
        #expect(status.soundFont == .loaded && status.name == "Generated" && status.presetCount == 3)
        try Self.send(core, Self.noteOn)
        #expect(Self.isA4(Self.level(core).hz))
        try Self.send(core, Self.octaveNote)
        try Self.send(core, [0x80, Self.a4Note, 0x00])
        _ = AudioRateTests.capture(core, frames: 2)
        try Self.send(core, [0x90, Self.a4Note, 0x64])
        #expect(Self.isA5(Self.level(core).hz))
    }

    /// The Devices pane can stop suggesting a restart as soon as the
    /// program reaches the board, even when it has not sounded a note.
    @Test(arguments: CoreKind.allCases) func midiConnectionActivity(kind: CoreKind) async throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let bank = try Self.soundFont(in: base, name: "Connection")
        let session = EmulatorSession()
        var configuration = BootTests.SessionTests.configuration(base: base)
        configuration.soundFont = ""
        try await session.start(configuration: configuration, kind: kind, audio: nil, paused: true)
        do {
            try await session.setSetting("USEMPU98", to: "true")
            try await session.reset()
            let command = Self.mpuCommand, data = Self.mpuData
            func programChange() async throws {
                try await session.perform { core in
                    try core.debugOut8(port: command, value: 0x3f)
                    try core.debugOut8(port: data, value: 0xc0)
                    try core.debugOut8(port: data, value: 0)
                }
            }
            try await programChange()
            #expect(try await session.midiStatus().bytes == 0)
            let status = try await session.setSoundFont(bank)
            #expect(status.ports == [.mpu98II] && session.midiBytes == 0)
            try await programChange()
            #expect(await BootTests.SessionTests.eventually { session.midiBytes > 0 })
            #expect(try await session.midiStatus().activeVoices == 0)
            #expect(session.midi == MIDISummary(status))
        } catch {
            await session.stop()
            throw error
        }
        await session.stop()
        #expect(session.midiBytes == 0)
    }

    /// 15c: the session's setSoundFont: one call at a time, the last one
    /// wins; an unusable file throws and keeps the SoundFont; nil removes
    /// it. The session publishes the SoundFont's state.
    @Test func sessionSetSoundFont() async throws {
        let base = try BootTests.makeBaseDirectory()
        defer { try? FileManager.default.removeItem(at: base) }
        let a = try Self.soundFont(in: base, name: "Bank A")
        let b = try Self.soundFont(in: base, name: "Bank B")
        let bad = base.appending(path: "bad.sf2")
        try Data("not a SoundFont".utf8).write(to: bad)
        let session = EmulatorSession()
        var configuration = BootTests.SessionTests.configuration(base: base)
        configuration.soundFont = ""
        try await session.start(configuration: configuration, kind: .pc9821, audio: nil, paused: true)
        try await session.setSetting("USEMPU98", to: "true")
        try await session.reset()

        let first = Task { try await session.setSoundFont(a) }
        let second = Task { try await session.setSoundFont(b) }
        let (statusA, statusB) = try await (first.value, second.value)
        #expect(statusA.name == "Bank A" && statusB.name == "Bank B")
        #expect(try await session.midiStatus().name == "Bank B")
        #expect(session.midi == MIDISummary(statusB))
        #expect(session.midi.ports == [.mpu98II])

        do {
            try await session.setSoundFont(bad)
            Issue.record("an unusable file installed")
        } catch let error as SoundFontError {
            #expect(error.info.state == .unusable && error.info.problem == .notSoundFont)
        }
        #expect(try await session.midiStatus().name == "Bank B")

        let removed = try await session.setSoundFont(nil)
        #expect(removed.soundFont == .none && removed.ports.isEmpty)
        #expect(session.midi == MIDISummary(removed))
        await session.stop()
        await #expect(throws: EmulatorSessionError.self) { try await session.setSoundFont(a) }
    }
}

extension BootTests {
    /// State files across builds. Run in every build (default, NP2A_MIDI=0,
    /// an earlier commit's): with NP2A_TEST_MIDI_STATE_WRITE set to a
    /// directory, a build with MIDI output writes states with a note held
    /// through the MPU-PC98II (default, GM, GS, XG and XGlite) and the test bank
    /// there; with NP2A_TEST_MIDI_STATE_READ set to a directory, every build
    /// loads the states in it: they load, the machine runs on, and a build
    /// with MIDI output plays them back as their sections say (a state with
    /// a section goes on sounding; one without is silent, running status
    /// reset).
    @MainActor
    @Suite struct MIDIStateCompatibilityTests {
        static let environment = ProcessInfo.processInfo.environment

        // The host's module choice is intentionally independent of a state.
        // Match it on both sides. Older fixtures use the default profile.
        static let modules = [("midi-gm", 1), ("midi-sc88", 4), ("midi-xg", 6), ("midi-xglite", 8)]

        @Test(arguments: CoreKind.allCases) func statesAcrossBuilds(kind: CoreKind) throws {
            let midi = EmulatorCore.hasFeature(.midi, kind: kind)
            if let write = Self.environment["NP2A_TEST_MIDI_STATE_WRITE"].map(URL.init(fileURLWithPath:)), midi {
                try FileManager.default.createDirectory(at: write, withIntermediateDirectories: true)
                let font = try MIDITests.soundFont(in: write)
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                let core = try MIDITests.core(base: base, soundFont: font, kind: kind)
                func writeNote(_ prefix: String) throws {
                    try MIDITests.send(core, MIDITests.octaveNote)
                    _ = AudioRateTests.capture(core, frames: 3)
                    let url = write.appending(path: "\(prefix)-\(kind.rawValue).s0")
                    try? FileManager.default.removeItem(at: url)
                    try core.saveState(to: url)
                    #expect(try MIDITests.stateRecords(url)["CMMPU98"] != nil)
                    try core.midiPanic()
                }
                try writeNote("midi")
                for (prefix, module) in Self.modules {
                    try core.setSetting("mpu98mod", to: String(module))
                    try writeNote(prefix)
                }
            }
            guard let read = Self.environment["NP2A_TEST_MIDI_STATE_READ"].map(URL.init(fileURLWithPath:)) else { return }
            let states = try FileManager.default.contentsOfDirectory(at: read, includingPropertiesForKeys: nil)
                .filter { $0.lastPathComponent.hasSuffix("-\(kind.rawValue).s0") }
            #expect(!states.isEmpty, "no state for \(kind.rawValue) in \(read.path)")
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let font = midi ? try MIDITests.soundFont(in: base) : nil
            for url in states {
                let name = url.lastPathComponent
                let module = Self.modules.first { name == "\($0.0)-\(kind.rawValue).s0" }?.1
                let settings = midi ? module.map { [("mpu98mod", String($0))] } ?? [] : []
                let core = try MIDITests.core(base: base, soundFont: font, settings: settings, kind: kind)
                let hasSection = try MIDITests.stateRecords(url)["CMMPU98"] != nil
                let frames = core.frameCount
                try core.loadState(from: url)
                guard midi else {
                    core.run(frames: 5)
                    #expect(core.frameCount == frames + 5, "\(name)")
                    continue
                }
                let state = try core.debugMIDIState().units[0]
                if hasSection {
                    #expect(state.restore == .sameSoundFont && state.restruck == 1, "\(name)")
                    let unit = try core.debugMIDI().units[0]
                    if let module { #expect(unit.profile == module, "\(name)") }
                    #expect(unit.parts[0].program == 1 && unit.parts[0].hasPreset, "\(name)")
                    let level = MIDITests.level(core)
                    #expect(MIDITests.isA5(level.hz), "\(name)")
                    print("\(name) restored peak=\(level.peak) at \(level.hz ?? 0) Hz")
                } else {
                    #expect(state.restore == .none && state.runningStatus == 0, "\(name)")
                    #expect(try core.midiStatus().activeVoices == 0, "\(name)")
                    try MIDITests.send(core, [MIDITests.a4Note, 0x64])
                    #expect(MIDITests.level(core).peak == 0, "\(name)")
                }
            }
        }
    }
}
