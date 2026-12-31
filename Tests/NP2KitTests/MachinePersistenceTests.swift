//
// MachinePersistenceTests.swift: settings and saved data across machine types.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

extension BootTests {
    @Suite struct MachinePersistenceTests {
        static func pc9821Ini(hardDisk: String, font: String = "") -> String {
            """
            [NP2A]
            pc_model=VM
            clk_mult=16
            ExMemory=13
            FPU_TYPE=1
            cpu_fami=6
            fontfile=\(font)
            HDD1FILE=\(hardDisk)
            IDE1TYPE=1
            use_hdrv=true
            SampleHz=48000
            USEMPU98=true
            USE_SMPU=false
            """
        }

        /// key=value lines of an ini file, in order.
        static func entries(_ ini: String) -> [(key: String, value: String)] {
            ini.split(whereSeparator: \.isNewline).compactMap { line in
                guard !line.hasPrefix("["), let equals = line.firstIndex(of: "=") else { return nil }
                return (String(line[..<equals]), String(line[line.index(after: equals)...]))
            }
        }

        /// A value the checks reject falls back on its own (to the default,
        /// or into its range): the values after it in the file still count.
        @Test func rejectedValuesLeaveTheOthers() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let ini = """
                [NP2A]
                pc_model=PC-9821
                clk_base=abc
                not a setting
                NOSUCHKY=1
                clk_mult=0
                ExMemory=60000
                SampleHz=12345
                Latencys=5
                FPU_TYPE=9
                CPUSPEED=150
                SNDboard=14
                BEEP_vol=2
                keyrepeat_delay=600
                USE144FD=true
                Seek_Snd=true
                RPal_tim=40
                """
            try ini.write(to: base.appending(path: "np2a.ini"), atomically: true, encoding: .utf8)
            let core = try EmulatorCore(configuration: SettingsTests.config(base: base, load: true))
            #expect(core.setting("pc_model") == EmulatorCore.settingDefault("pc_model", kind: .pc9821))
            #expect(core.setting("clk_base") == EmulatorCore.settingDefault("clk_base", kind: .pc9821))
            #expect(core.setting("clk_mult") == "1")
            #expect(core.setting("ExMemory") == "4000")
            #expect(core.setting("SampleHz") == "44100")
            #expect(core.setting("Latencys") == "20")
            #expect(core.setting("FPU_TYPE") == "2")
            for (key, value) in [("CPUSPEED", "150"), ("SNDboard", "14"), ("BEEP_vol", "2"), ("keyrepeat_delay", "600"),
                                 ("USE144FD", "true"), ("Seek_Snd", "true"), ("RPal_tim", "40")] {
                #expect(core.setting(key) == value, "\(key)")
            }
        }

        /// The sections of an ini file in order: each with its text from its
        /// header line to the next header, line feeds included.
        static func sections(_ text: String) -> [(name: String, text: String)] {
            var result: [(name: String, text: String)] = []
            for line in text.split(separator: "\n", omittingEmptySubsequences: false).dropLast() {
                if line.hasPrefix("["), let close = line.firstIndex(of: "]") {
                    result.append((String(line[line.index(after: line.startIndex)..<close]), ""))
                }
                guard !result.isEmpty else { continue }
                result[result.count - 1].text += line + "\n"
            }
            return result
        }

        /// Each core reads and writes only its own section, leaving the
        /// other section byte for byte intact.
        @Test func machineTypesKeepTheirOwnSections() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let hardDisk = base.appending(path: "pc9821.hdi")
            try EmulatorCore.createHardDisk(at: hardDisk, format: .hdi, sizeMB: 5)
            let ini = base.appending(path: "np2a.ini")
            let ini21 = Self.pc9821Ini(hardDisk: hardDisk.path)
            let original = Data((ini21 + "\n").utf8)
            try original.write(to: ini)
            let entries21 = Self.entries(ini21)
            let own98 = ["ExMemory": "7", "clk_mult": "8", "FPU_TYPE": "1", "cpu_fami": "5", "GRCG_EGC": "1"]

            do {
                let core = try EmulatorCore(configuration: SettingsTests.config(base: base, load: true), kind: .pc9801)
                for key in ["ExMemory", "clk_mult", "pc_model", "SampleHz", "DIPswtch", "HDD1FILE", "FPU_TYPE",
                            "cpu_fami", "GRCG_EGC", "color16b"] {
                    #expect(core.setting(key) == EmulatorCore.settingDefault(key, kind: .pc9801), "\(key)")
                }
                for (key, value) in own98 {
                    try core.setSetting(key, to: value)
                }
                try core.saveSettings()
            }
            let after98 = try Data(contentsOf: ini)
            #expect(after98.starts(with: original))
            let sections98 = Self.sections(String(decoding: after98, as: UTF8.self))
            #expect(sections98.map(\.name) == ["NP2A", "NP2A.PC9801"])
            let written98 = Self.entries(try #require(sections98.last).text)
            #expect(written98.map(\.key) == EmulatorCore.settingKeys(kind: .pc9801))
            for (key, value) in own98 {
                #expect(written98.first { $0.key == key }?.value == value, "\(key)")
            }

            do {
                let core = try EmulatorCore(configuration: SettingsTests.config(base: base, load: true), kind: .pc9821)
                for (key, value) in entries21 where EmulatorCore.settingInfo(key, kind: .pc9821) != nil {
                    #expect(core.setting(key) == value, "\(key)")
                }
                try core.setSetting("clk_mult", to: "12")
                try core.saveSettings()
            }
            let sections21 = Self.sections(String(decoding: try Data(contentsOf: ini), as: UTF8.self))
            #expect(sections21.map(\.name) == ["NP2A", "NP2A.PC9801"])
            #expect(sections21.last?.text == sections98.last?.text)
            let written21 = Self.entries(try #require(sections21.first).text)
            for (key, value) in entries21 where EmulatorCore.settingInfo(key, kind: .pc9821) != nil {
                #expect(written21.first { $0.key == key }?.value == (key == "clk_mult" ? "12" : value), "\(key)")
            }

            let core = try EmulatorCore(configuration: SettingsTests.config(base: base, load: true), kind: .pc9801)
            for (key, value) in own98 {
                #expect(core.setting(key) == value, "\(key)")
            }
        }

        /// Every file under a directory, by its path from there, with its
        /// bytes.
        static func files(in base: URL) throws -> [String: Data] {
            let root = base.resolvingSymlinksInPath().path
            var result: [String: Data] = [:]
            let enumerator = FileManager.default.enumerator(at: base, includingPropertiesForKeys: [.isRegularFileKey])
            while let url = enumerator?.nextObject() as? URL {
                guard try url.resourceValues(forKeys: [.isRegularFileKey]).isRegularFile == true else { continue }
                let path = url.resolvingSymlinksInPath().path
                result[String(path.dropFirst(root.count + 1))] = try Data(contentsOf: url)
            }
            return result
        }

        /// Switching to PC-9801, saving and resuming preserves PC-9821
        /// settings, states, disk access and shared preferences.
        @MainActor
        @Test func thePC9801MachineLeavesExistingDataAlone() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let library = EmulatorLibrary(baseDirectory: base)
            try library.prepare()
            let hardDisk = base.appending(path: "pc9821.hdi")
            try EmulatorCore.createHardDisk(at: hardDisk, format: .hdi, sizeMB: 5)
            let floppy = base.appending(path: "pc9821.hdm")
            try TestDisks.writeBootFloppy(to: floppy)
            let floppy98 = base.appending(path: "pc9801.hdm")
            try TestDisks.writeBootFloppy(to: floppy98, message: "NP2A PC9801 OK")
            let font = base.appending(path: "font.bmp")
            try Data(count: 64).write(to: font)
            let shared = base.appending(path: "Shared", directoryHint: .isDirectory)
            try FileManager.default.createDirectory(at: shared, withIntermediateDirectories: true)
            let shared98 = base.appending(path: "Shared98", directoryHint: .isDirectory)
            try FileManager.default.createDirectory(at: shared98, withIntermediateDirectories: true)
            let ini21 = Self.pc9821Ini(hardDisk: hardDisk.path, font: font.path)
            try Data((ini21 + "\n").utf8).write(to: library.settingsFile)

            // The PC-9821 machine's states and resume record, made with that
            // np2a.ini (and not saving it).
            var configuration21 = library.configuration(for: .pc9821)
            #expect(configuration21.initialSettings.isEmpty)
            configuration21.saveSettings = false
            configuration21.deterministic = true
            do {
                let core = try EmulatorCore(configuration: configuration21, kind: .pc9821)
                try core.insertFloppy(drive: 0, url: floppy)
                core.run(frames: 120)
                try core.saveState(to: library.stateURL(slot: 1, kind: .pc9821))
                core.run(frames: 30)
                try core.saveState(to: library.stateURL(slot: 10, kind: .pc9821))
            }
            var tracker = ResetTracker()
            tracker.machineWasReset(settings: ["clk_mult": "16"], images: ["ide0": hardDisk.path])
            let resume21 = library.resumeFile(kind: .pc9821)
            do {
                let session = EmulatorSession()
                try await session.start(configuration: configuration21, kind: .pc9821, audio: nil, paused: true)
                try await session.runFrames(60)
                try await resume21.saveAndStop(session, tracker: tracker)
            }
            #expect(resume21.exists)

            let store = RecordingPreferenceStore()
            AppPreferences(store: store).volume = 0.35
            do {
                let bookmarks = BookmarkStore(defaults: store, machine: .pc9821)
                bookmarks.setMounted(hardDisk, slot: .hardDisk(.ide(0)), kind: .hardDisk)
                bookmarks.setMounted(floppy, slot: .floppy(0), kind: .floppy)
                bookmarks.addRecent(floppy, kind: .floppy)
                bookmarks.setFile(font, name: "fontFile")
                bookmarks.setFolder(shared, name: "sharedFolder")
                bookmarks.endAllAccess()
            }

            let files = try Self.files(in: base)
            let preferences = store.values
            store.writes.removeAll()
            #expect(files.keys.contains("np2a.ini"))
            #expect(files.keys.contains("States/slot1.np2s") && files.keys.contains("States/slot10.np2s"))

            // The first use of the PC-9801 machine.
            let seed = library.firstUseSettings(for: .pc9801)
            #expect(seed == [.init("fontfile", font.path), .init("USEMPU98", "true"), .init("USE_SMPU", "false")])
            let configuration01 = library.configuration(for: .pc9801)
            #expect(configuration01.initialSettings == seed)
            #expect(configuration01.saveSettings)
            let bookmarks = BookmarkStore(defaults: store, machine: .pc9801)
            #expect(bookmarks.copyFile(name: "fontFile", from: .pc9821))
            #expect(bookmarks.restoreFile(name: "fontFile")?.lastPathComponent == font.lastPathComponent)
            #expect(bookmarks.folderPath(name: "sharedFolder") == nil)
            #expect(bookmarks.restoreMounted().isEmpty)
            bookmarks.setMounted(floppy98, slot: .floppy(0), kind: .floppy)
            bookmarks.setFolder(shared98, name: "sharedFolder")
            #expect(bookmarks.accessFolder(name: "sharedFolder", mode: .readWrite)?.lastPathComponent == "Shared98")
            let resume01 = library.resumeFile(kind: .pc9801)
            do {
                let session = EmulatorSession()
                try await session.start(configuration: configuration01, kind: .pc9801, audio: nil, paused: true)
                for key in ["ExMemory", "clk_mult", "use_hdrv", "hdrvroot", "HDD1FILE", "SampleHz"] {
                    #expect(try await session.setting(key) == EmulatorCore.settingDefault(key, kind: .pc9801), "\(key)")
                }
                for entry in seed {
                    #expect(try await session.setting(entry.key) == entry.value, "\(entry.key)")
                }
                try await session.insertFloppy(drive: 0, url: floppy98)
                try await session.setSetting("clk_mult", to: "8")
                try await session.runFrames(120)
                try await session.saveState(to: library.stateURL(slot: 1, kind: .pc9801))
                try await session.saveState(to: library.stateURL(slot: 10, kind: .pc9801))
                try await session.loadState(from: library.stateURL(slot: 1, kind: .pc9801))
                await #expect(throws: MachineTypeMismatch(expected: .pc9801, found: .pc9821)) {
                    try await session.loadState(from: library.stateURL(slot: 1, kind: .pc9821))
                }
                #expect(await resume21.load(into: session) == .otherMachineType)
                try await session.runFrames(30)
                try await session.ejectFloppy(drive: 0)
                try await resume01.saveAndStop(session, tracker: tracker)
            }
            #expect(resume01.exists)
            // A second use: no seeding; its own settings, its resume record.
            #expect(library.firstUseSettings(for: .pc9801).isEmpty)
            do {
                let session = EmulatorSession()
                try await session.start(configuration: library.configuration(for: .pc9801), kind: .pc9801,
                                        audio: nil, paused: true)
                #expect(try await session.setting("clk_mult") == "8")
                #expect(await resume01.load(into: session) == .resumed(tracker))
                try await session.runFrames(10)
                await session.stop()
            }
            bookmarks.endAllAccess()

            // The files there were: the same bytes; np2a.ini with its bytes
            // first, then [NP2A.PC9801].
            let after = try Self.files(in: base)
            for (path, data) in files where path != "np2a.ini" {
                #expect(after[path] == data, "\(path) changed")
            }
            let ini = try #require(after["np2a.ini"])
            #expect(ini.starts(with: try #require(files["np2a.ini"])))
            #expect(Self.sections(String(decoding: ini, as: UTF8.self)).map(\.name) == ["NP2A", "NP2A.PC9801"])
            let added = Set(after.keys).subtracting(files.keys)
            #expect(added == ["States/slot1.pc9801.np2s", "States/slot10.pc9801.np2s"], "\(added.sorted())")
            #expect(added.allSatisfy { $0.contains(".pc9801.") })
            // The preferences there were: the same values; only keys of the
            // PC-9801 machine written.
            let kept = store.values.filter { preferences.keys.contains($0.key) }
            #expect(NSDictionary(dictionary: kept).isEqual(to: preferences))
            #expect(!store.writes.isEmpty)
            #expect(store.writes.allSatisfy { $0.hasSuffix(".pc9801") }, "\(store.writes)")
            #expect(Set(store.values.keys).subtracting(preferences.keys).allSatisfy { $0.hasSuffix(".pc9801") })

            // The PC-9821 machine reads it all as before.
            let reloaded = BookmarkStore(defaults: store, machine: .pc9821)
            #expect(Set(reloaded.mounted.keys) == ["ide0", "fdd0"])
            #expect(reloaded.recents.map(\.name) == ["pc9821.hdm"])
            #expect(reloaded.recents.first?.machines == [.pc9821])
            let mounts = reloaded.restoreMounted()
            #expect(mounts[.floppy(0)]?.lastPathComponent == floppy.lastPathComponent)
            #expect(mounts[.hardDisk(.ide(0))]?.lastPathComponent == hardDisk.lastPathComponent)
            #expect(reloaded.restoreFile(name: "fontFile")?.lastPathComponent == "font.bmp")
            #expect(reloaded.folderPath(name: "sharedFolder").map { $0.hasSuffix("/Shared") || $0.hasSuffix("/Shared/") } == true)
            reloaded.endAllAccess()
            do {
                let session = EmulatorSession()
                try await session.start(configuration: configuration21, kind: .pc9821, audio: nil, paused: true)
                #expect(await resume21.load(into: session) == .resumed(tracker))
                await session.stop()
            }
            let core = try EmulatorCore(configuration: configuration21, kind: .pc9821)
            for (key, value) in Self.entries(ini21) where EmulatorCore.settingInfo(key, kind: .pc9821) != nil {
                #expect(core.setting(key) == value, "\(key)")
            }
            try core.loadState(from: library.stateURL(slot: 10, kind: .pc9821))
            #expect(throws: MachineTypeMismatch(expected: .pc9821, found: .pc9801)) {
                try core.loadState(from: library.stateURL(slot: 10, kind: .pc9801))
            }
        }

        /// [D5] The first use of the PC-9801 machine takes the font file and
        /// the MIDI settings from [NP2A] (the last line of a key, in any
        /// case, as the core reads them), nothing else: not the shared
        /// folder, not the machine's settings, not the SoundFont (one for
        /// both machine types: the app hands it to whichever core starts). Once its section exists (in
        /// any case, with spaces around the name, even empty), nothing more
        /// is copied, and [NP2A] keeps its bytes.
        @MainActor
        @Test func firstUseSeedsThePC9801MachineOnce() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let library = EmulatorLibrary(baseDirectory: base)
            try library.prepare()
            #expect(library.firstUseSettings(for: .pc9801).isEmpty, "no np2a.ini")
            let midi = EmulatorCore.hasFeature(.midi, kind: .pc9801)
            let soundFont = midi ? try MIDITests.soundFont(in: base).path : "/nowhere/gm.sf2"
            let text = """
                [NP2A]
                fontfile=/nowhere/font.bmp
                FONT_ROM=false
                SND_ROM=false
                USE_BIOS=true
                sf2_file=\(soundFont)
                mpu98mod=2
                smpuAmod=1
                smpuBmod=3
                volume_V=90
                USEMPU98=false
                USE_SMPU=true
                use_hdrv=true
                hdrvroot=\(base.path)
                hdrv_acc=3
                ExMemory=64
                clk_mult=16
                VOLUME_V=100

                """
            try Data(text.utf8).write(to: library.settingsFile)
            let original = try Data(contentsOf: library.settingsFile)
            let target = CoreCatalog(.pc9801)
            let expected: [SettingsFile.Entry] = [
                .init("fontfile", "/nowhere/font.bmp"), .init("FONT_ROM", "false"), .init("mpu98mod", "2"),
                .init("smpuAmod", "1"), .init("smpuBmod", "3"), .init("volume_V", "100"),
                .init("USEMPU98", "false"), .init("USE_SMPU", "true"),
            ].filter { target.has($0.key) }
            #expect(expected.count == (midi ? 8 : 4))
            #expect(!EmulatorLibrary.firstUseKeys.contains("sf2_file"))
            #expect(library.firstUseSettings(for: .pc9801) == expected)
            #expect(library.firstUseSettings(for: .pc9821).isEmpty)
            #expect(library.configuration(for: .pc9821).initialSettings.isEmpty)
            #expect(Set(EmulatorLibrary.firstUseKeys).isDisjoint(with: SettingsFile.sharedFolderKeys))
            // Line ends of Windows.
            try Data(text.replacingOccurrences(of: "\n", with: "\r\n").utf8).write(to: library.settingsFile)
            #expect(library.firstUseSettings(for: .pc9801) == expected)
            // What counts as the PC-9801 machine's section, as the core
            // matches it, and what does not.
            for header in ["[ np2a.pc9801 ]", "[NP2A.PC9801]\t", "[Np2a.Pc9801]"] {
                try Data((text + header + "\n").utf8).write(to: library.settingsFile)
                #expect(library.firstUseSettings(for: .pc9801).isEmpty, "\(header)")
            }
            for header in ["[NP2A.PC9801x]", ";[NP2A.PC9801]", "[NekoProjectII]", "[NP2A]"] {
                try Data((text + header + "\n").utf8).write(to: library.settingsFile)
                #expect(library.firstUseSettings(for: .pc9801) == expected, "\(header)")
            }
            try original.write(to: library.settingsFile)

            // The seed reaches the PC-9801 core, and the rest is its default.
            var configuration = library.configuration(for: .pc9801)
            configuration.deterministic = true
            #expect(configuration.initialSettings == expected)
            do {
                let core = try EmulatorCore(configuration: configuration, kind: .pc9801)
                #expect(core.setting("USE_BIOS") == "false")
                #expect(core.setting("SND_ROM") == "true")
                for entry in expected {
                    #expect(core.setting(entry.key) == entry.value, "\(entry.key)")
                }
                for key in ["use_hdrv", "hdrvroot", "hdrv_acc", "ExMemory", "clk_mult"] {
                    #expect(core.setting(key) == EmulatorCore.settingDefault(key, kind: .pc9801), "\(key)")
                }
                try core.setSetting("clk_mult", to: "8")
                if midi {
                    try core.setSetting("volume_V", to: "50")
                }
            }
            let after = try Data(contentsOf: library.settingsFile)
            #expect(after.starts(with: original))
            #expect(library.firstUseSettings(for: .pc9801).isEmpty)
            // The second use: the machine's own values.
            configuration = library.configuration(for: .pc9801)
            configuration.deterministic = true
            #expect(configuration.initialSettings.isEmpty)
            let core = try EmulatorCore(configuration: configuration, kind: .pc9801)
            #expect(core.setting("clk_mult") == "8")
            if midi {
                #expect(core.setting("volume_V") == "50")
            }
        }

        /// Appending a section preserves PC-9821 settings across line endings.
        @Test(arguments: ["no final line feed", "CRLF", "CRLF without a final line end"])
        func iniShapesKeepTheirSections(shape: String) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let hardDisk = base.appending(path: "pc9821.hdi")
            try EmulatorCore.createHardDisk(at: hardDisk, format: .hdi, sizeMB: 5)
            // A last line the core reads as other than its default.
            let lf = Self.pc9821Ini(hardDisk: hardDisk.path) + "\nRPal_tim=40"
            var text = shape.hasPrefix("CRLF") ? lf.replacingOccurrences(of: "\n", with: "\r\n") : lf
            if shape == "CRLF" { text += "\r\n" }
            let original = Data(text.utf8)
            let ini = base.appending(path: "np2a.ini")
            try original.write(to: ini)
            do {
                let core = try EmulatorCore(configuration: SettingsTests.config(base: base, load: true), kind: .pc9801)
                #expect(core.setting("RPal_tim") == EmulatorCore.settingDefault("RPal_tim", kind: .pc9801))
                try core.setSetting("clk_mult", to: "8")
                try core.setSetting("RPal_tim", to: "48")
                try core.saveSettings()
            }
            let after = try Data(contentsOf: ini)
            #expect(after.starts(with: original))
            let headers = String(decoding: after, as: UTF8.self).components(separatedBy: .newlines)
                .map { $0.trimmingCharacters(in: .whitespaces) }.filter { $0.hasPrefix("[") }
            #expect(headers == ["[NP2A]", "[NP2A.PC9801]"])
            var expected: [String: String] = [:]
            for (key, value) in Self.entries(lf) {
                expected[key] = value
            }
            #expect(expected["RPal_tim"] == "40" && expected["clk_mult"] == "16")
            do {
                let core = try EmulatorCore(configuration: SettingsTests.config(base: base, load: true), kind: .pc9821)
                for (key, value) in expected where EmulatorCore.settingInfo(key, kind: .pc9821) != nil {
                    #expect(core.setting(key) == value, "\(shape): \(key)")
                }
            }
            let core = try EmulatorCore(configuration: SettingsTests.config(base: base, load: true), kind: .pc9801)
            #expect(core.setting("clk_mult") == "8")
            #expect(core.setting("RPal_tim") == "48")
        }
    }
}
