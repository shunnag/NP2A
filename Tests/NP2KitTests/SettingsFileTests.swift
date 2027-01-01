//
// SettingsFileTests.swift: File > Export Settings… and Import Settings….
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

extension BootTests {
    @MainActor
    @Suite struct SettingsFileTests {
        /// An exported file reads back as it was written, under the machine
        /// type's own section, which the other machine type does not read.
        @Test(arguments: CoreKind.allCases) func exportReadsBack(kind: CoreKind) throws {
            let entries = [SettingsFile.Entry("pc_model", "VX"), SettingsFile.Entry("clk_mult", "20"),
                           SettingsFile.Entry("fontfile", "/Users/a/フォント.bmp"), SettingsFile.Entry("DIPswtch", "3e f3 7b")]
            let text = SettingsFile.export(entries, for: kind)
            #expect(text.hasPrefix(kind == .pc9821 ? "[NP2A]\n" : "[NP2A.PC9801]\n"))
            #expect(SettingsFile.entries(in: text, for: kind) == entries)
            #expect(SettingsFile.entries(in: text, for: kind == .pc9821 ? .pc9801 : .pc9821) == nil)
            #expect(SettingsFile.machineTypes(in: text) == [kind])
            #expect(SettingsFile.decode(Data(text.utf8)) == text)
        }

        /// A file with both machine types' sections (a copy of np2a.ini):
        /// each machine type takes its own section and nothing of the
        /// other's, whose defaults and ranges differ (ExMemory, SYSIOMSK).
        /// A file of NP2kai for Windows' PC-9801 build ([NekoProjectII]
        /// only) has nothing for the PC-9821 machine, and the reverse.
        @Test func eachMachineTypeReadsItsOwnSections() throws {
            let text = """
                [NP2A]
                ExMemory=32
                SYSIOMSK=00d1
                DIPswtch=3e f3 7b
                HDD1FILE=/disks/9821.hdi
                IDE1TYPE=1
                [NekoProject21]
                clk_mult=12
                ExMemory=64
                [ np2a.pc9801 ]
                ExMemory=7
                SYSIOMSK=ff00
                DIPswtch=3e f3 fb
                HDD1FILE=/disks/9801.hdi
                GRCG_EGC=1
                [NekoProjectII]
                clk_mult=4
                ExMemory=1
                """
            #expect(SettingsFile.machineTypes(in: text) == [.pc9821, .pc9801])
            let pc9821 = try #require(SettingsFile.entries(in: text, for: .pc9821))
            #expect(pc9821 == [SettingsFile.Entry("clk_mult", "12"), SettingsFile.Entry("ExMemory", "32"),
                               SettingsFile.Entry("SYSIOMSK", "00d1"), SettingsFile.Entry("DIPswtch", "3e f3 7b"),
                               SettingsFile.Entry("HDD1FILE", "/disks/9821.hdi"), SettingsFile.Entry("IDE1TYPE", "1")])
            let pc9801 = try #require(SettingsFile.entries(in: text, for: .pc9801))
            #expect(pc9801 == [SettingsFile.Entry("clk_mult", "4"), SettingsFile.Entry("ExMemory", "7"),
                               SettingsFile.Entry("SYSIOMSK", "ff00"), SettingsFile.Entry("DIPswtch", "3e f3 fb"),
                               SettingsFile.Entry("HDD1FILE", "/disks/9801.hdi"), SettingsFile.Entry("GRCG_EGC", "1")])
            #expect(Set(pc9821.map(\.value)).isDisjoint(with: ["7", "ff00", "3e f3 fb", "/disks/9801.hdi", "4"]))
            #expect(Set(pc9801.map(\.value)).isDisjoint(with: ["32", "00d1", "3e f3 7b", "/disks/9821.hdi", "12", "64"]))

            // [NekoProjectII] only: nothing for the PC-9821 machine (an
            // import that this build no longer takes there).
            let pc9801Only = "[NekoProjectII]\r\nclk_mult=8\r\nExMemory=1\r\n"
            #expect(SettingsFile.entries(in: pc9801Only, for: .pc9821) == nil)
            #expect(SettingsFile.entries(in: pc9801Only, for: .pc9801)
                    == [SettingsFile.Entry("clk_mult", "8"), SettingsFile.Entry("ExMemory", "1")])
            #expect(SettingsFile.machineTypes(in: pc9801Only) == [.pc9801])
            #expect(SettingsFile.entries(in: "[NekoProject21]\nclk_mult=8\n", for: .pc9801) == nil)
            #expect(SettingsFile.machineTypes(in: "[Other]\nclk_mult=8\n").isEmpty)

            // Keys the PC-9801 machine lacks are skipped and reported; the
            // known keys are the machine type's own.
            let plan = SettingsFile.plan(pc9821, current: [:], for: .pc9801)
            #expect(plan.absent == ["IDE1TYPE"])
            #expect(plan.unknown.isEmpty)
            let back = SettingsFile.plan(pc9801, current: [:], for: .pc9821)
            #expect(back.absent.isEmpty, "the PC-9821 machine has every key")
        }

        /// An ini file of NP2kai for Windows: Shift_JIS, CRLF line ends,
        /// [NekoProject21] among other sections, keys in another case,
        /// comments. Its keys are taken, [NP2A] wins over it, and the other
        /// sections are left alone.
        @Test func readsWindowsFiles() throws {
            let windows = "; NP2kai\r\n[NekoProject21]\r\nWindposx=10\r\nCLK_MULT=16\r\n"
                + "fontfile=C:\\NP2\\フォント.bmp\r\n  ExMemory = 7 \r\n# comment\r\n"
                + "[NP2 tool]\r\nclk_mult=4\r\n[NP2A]\r\nExMemory=13\r\n"
            let data = try #require(windows.data(using: .shiftJIS))
            #expect(String(data: data, encoding: .utf8) == nil, "the test file is not UTF-8")
            let text = try #require(SettingsFile.decode(data))
            let entries = try #require(SettingsFile.entries(in: text, for: .pc9821))
            #expect(entries == [SettingsFile.Entry("Windposx", "10"), SettingsFile.Entry("clk_mult", "16"),
                                SettingsFile.Entry("fontfile", "C:\\NP2\\フォント.bmp"),
                                SettingsFile.Entry("ExMemory", "13")])
            #expect(SettingsFile.entries(in: text, for: .pc9801) == nil)
            #expect(SettingsFile.entries(in: "[Other]\nclk_mult=4\n", for: .pc9821) == nil)
            #expect(SettingsFile.entries(in: "clk_mult=4\n", for: .pc9821) == nil)
        }

        /// The Unicode builds of NP2kai for Windows write UTF-16LE after a
        /// byte order mark (common/profile.c with OSLANG_UCS2); other ports
        /// write UTF-8 after one. np2.exe (PC-9801) writes [NekoProjectII],
        /// which only the PC-9801 machine reads.
        @Test func readsByteOrderMarks() throws {
            let text = "[NekoProjectII]\r\nclk_mult=8\r\nExMemory=1\r\n[NekoProject21]\r\nfontfile=C:\\フォント.bmp\r\nExMemory=7\r\n"
            let expected = [SettingsFile.Entry("fontfile", "C:\\フォント.bmp"), SettingsFile.Entry("ExMemory", "7")]
            let expected98 = [SettingsFile.Entry("clk_mult", "8"), SettingsFile.Entry("ExMemory", "1")]
            var utf16LE = Data([0xff, 0xfe])
            utf16LE.append(try #require(text.data(using: .utf16LittleEndian)))
            var utf16BE = Data([0xfe, 0xff])
            utf16BE.append(try #require(text.data(using: .utf16BigEndian)))
            var utf8 = Data([0xef, 0xbb, 0xbf])
            utf8.append(Data(text.utf8))
            for data in [utf16LE, utf16BE, utf8] {
                let decoded = try #require(SettingsFile.decode(data))
                #expect(decoded == text)
                #expect(SettingsFile.entries(in: decoded, for: .pc9821) == expected)
                #expect(SettingsFile.entries(in: decoded, for: .pc9801) == expected98)
            }
            // A mark left in the text does not hide the first section.
            #expect(SettingsFile.entries(in: "\u{FEFF}[NekoProject21]\nclk_mult=8\n", for: .pc9821)
                    == [SettingsFile.Entry("clk_mult", "8")])
        }

        /// Import sorts a file's keys: settings to set, paths to ask about,
        /// the shared folder's never, keys NP2A lacks, and values that are
        /// the current ones.
        @Test func importPlan() {
            let entries = [
                SettingsFile.Entry("clk_mult", "16"), SettingsFile.Entry("ExMemory", "13"),
                SettingsFile.Entry("fontfile", "/fonts/font.bmp"), SettingsFile.Entry("HDD1FILE", "/disks/a.hdi"),
                SettingsFile.Entry("use_hdrv", "true"), SettingsFile.Entry("hdrv_acc", "7"),
                SettingsFile.Entry("hdrvroot", "/Users"), SettingsFile.Entry("WINSNAP", "1"),
                SettingsFile.Entry("Joy1_btn", "01 02 02 01"), SettingsFile.Entry("pc_model", "VX"),
                SettingsFile.Entry("biospath", "/bios"), SettingsFile.Entry("e_resume", "true"),
            ]
            let plan = SettingsFile.plan(entries, current: ["clk_mult": "20", "ExMemory": "13", "pc_model": "VX",
                                                            "fontfile": "", "HDD1FILE": ""], for: .pc9821)
            #expect(plan.settings == [SettingsFile.Entry("clk_mult", "16")])
            #expect(plan.paths == [SettingsFile.Entry("fontfile", "/fonts/font.bmp"),
                                   SettingsFile.Entry("HDD1FILE", "/disks/a.hdi")])
            #expect(plan.sharedFolder == ["use_hdrv", "hdrv_acc", "hdrvroot"])
            #expect(plan.unknown == ["WINSNAP", "biospath"], "hidden keys are not imported")
            #expect(plan.preferences == [SettingsFile.Entry("Joy1_btn", "01 02 02 01"), SettingsFile.Entry("e_resume", "true")])
            #expect(plan.unchanged == ["ExMemory", "pc_model"])
            #expect(plan.absent.isEmpty)

            // The SoundFont is a path like the others: asked about, and set
            // only if the person agrees. Builds without MIDI output lack it.
            let soundFont = SettingsFile.plan([SettingsFile.Entry("sf2_file", "/sf/a.sf2")], current: ["sf2_file": ""],
                                              for: .pc9821)
            if EmulatorCore.hasFeature(.midi, kind: .pc9821) {
                #expect(soundFont.paths == [SettingsFile.Entry("sf2_file", "/sf/a.sf2")])
            } else {
                #expect(soundFont.unknown == ["sf2_file"])
            }
        }

        /// The import result mentions the shared folder only when the file
        /// names one that would change the sharing; an export from a machine
        /// that shared no folder (hdrvroot= empty) carries nothing to share.
        @Test func sharedFolderOnlyWhenTheFileNamesOne() {
            let sharing = ["use_hdrv": "true", "hdrvroot": "/Users/me/PC98", "hdrv_acc": "3"]
            let none = [SettingsFile.Entry("use_hdrv", "true"), SettingsFile.Entry("hdrvroot", ""),
                        SettingsFile.Entry("hdrv_acc", "0")]
            for current in [sharing, ["use_hdrv": "true", "hdrvroot": "", "hdrv_acc": "0"]] {
                let plan = SettingsFile.plan(none, current: current, for: .pc9821)
                #expect(plan.sharedFolder.isEmpty)
                #expect(plan.unchanged == ["use_hdrv", "hdrvroot", "hdrv_acc"])
            }
            // The same folder and permissions (true and 1 alike): nothing to say.
            let same = [SettingsFile.Entry("use_hdrv", "1"), SettingsFile.Entry("hdrvroot", "/Users/me/PC98"),
                        SettingsFile.Entry("hdrv_acc", "3")]
            #expect(SettingsFile.plan(same, current: sharing, for: .pc9821).sharedFolder.isEmpty)
            // Another folder, or the same one with more access: mentioned, not set.
            let other = [SettingsFile.Entry("hdrvroot", "/Users/me/Other"), SettingsFile.Entry("hdrv_acc", "7")]
            #expect(SettingsFile.plan(other, current: sharing, for: .pc9821).sharedFolder == ["hdrvroot", "hdrv_acc"])
            #expect(SettingsFile.plan(other, current: sharing, for: .pc9801).sharedFolder == ["hdrvroot", "hdrv_acc"])
            let more = [SettingsFile.Entry("hdrvroot", "/Users/me/PC98"), SettingsFile.Entry("hdrv_acc", "7")]
            #expect(SettingsFile.plan(more, current: sharing, for: .pc9821).sharedFolder == ["hdrv_acc"])
            if CoreCatalog(.pc9821).has("usehdrvn") {
                let nt = [SettingsFile.Entry("hdrvroot", "/Users/me/PC98"), SettingsFile.Entry("usehdrvn", "1")]
                let plan = SettingsFile.plan(nt, current: sharing, for: .pc9821)
                #expect(plan.settings.isEmpty && plan.paths.isEmpty)
                #expect(plan.sharedFolder == ["usehdrvn"])
                #expect(SettingsFile.plan(nt, current: sharing, for: .pc9801).absent == ["usehdrvn"])
            }
        }

        /// Export writes every setting np2a.ini holds except the hidden ones,
        /// which are exactly biospath (the ROM folder replaces it) and the
        /// keys nothing in the core reads; pc9861_j among them: only NP2kai
        /// for Windows' jumper picture (d_serial.cpp) edits pc9861jmp, no
        /// emulation code reads it.
        @Test(arguments: CoreKind.allCases) func exportsEveryKeyButTheHidden(kind: CoreKind) {
            let catalog = CoreCatalog(kind)
            let keys = catalog.keys
            let hidden = keys.filter { catalog.info($0)?.hidden ?? true }
            // The same keys are hidden in both machine types (those the
            // PC-9801 core has).
            #expect(Set(hidden) == Set(["biospath", "CPUSPEED", "IDEMWAIT", "MEMCHKMX", "pc9861_j", "STATSAVE",
                                        "TIMERFIX", "USE_GPIB", "USETHOOK"].filter(catalog.has)))
            #expect(SettingsFile.exportedKeys(for: kind) == keys.filter { !hidden.contains($0) })
            let text = SettingsFile.export(SettingsFile.exportedKeys(for: kind).map { SettingsFile.Entry($0, "v") }, for: kind)
            for key in keys {
                #expect(text.contains("\n\(key)=v\n") == !hidden.contains(key), "\(key)")
            }
        }

        /// The Windows keys NP2A keeps as preferences, as Windows writes them.
        @Test func importedPreferences() throws {
            let entries = try #require(SettingsFile.entries(in: "[NekoProject21]\njoy1_btn=01 02 06 05\nJoy1POVC=false\ne_resume=true\n",
                                                            for: .pc9821))
            #expect(entries.map(\.key) == ["Joy1_btn", "Joy1POVC", "e_resume"])
            let entries98 = try #require(SettingsFile.entries(in: "[NekoProjectII]\njoy1_btn=01 02 06 05\nJoy1POVC=false\ne_resume=true\n",
                                                              for: .pc9801))
            #expect(entries98 == entries)
            let mapping = try #require(GamepadButtonMapping(rawValue: "01 02 06 05"))
            #expect(entries.map(SettingsFile.preference) == [.gamepadButtons(mapping), .gamepadDPad(false), .resume(true)])
            #expect(SettingsFile.preference(SettingsFile.Entry("Joy1_btn", "01 02 09 05")) == nil)
            #expect(SettingsFile.preference(SettingsFile.Entry("e_resume", "yes")) == nil)
            #expect(SettingsFile.preference(SettingsFile.Entry("clk_mult", "16")) == nil)
        }

        /// Through a running machine: what one exports, another imports to
        /// the same settings; values the core does not take are reported and
        /// leave the setting as it was.
        @Test(arguments: CoreKind.allCases) func importsThroughTheCore(kind: CoreKind) async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let configuration = SessionTests.configuration(base: base)
            let keys = EmulatorCore.settingKeys(kind: kind)
            let exportedKeys = SettingsFile.exportedKeys(for: kind)

            let first = EmulatorSession()
            try await first.start(configuration: configuration, kind: kind, audio: nil, paused: true)
            for (key, value) in [("clk_mult", "16"), ("ExMemory", "7"), ("SNDboard", "68"), ("volume_F", "77"),
                                 ("LCD_MODE", "1"), ("DIPswtch", "3e f3 7b")] {
                try await first.setSetting(key, to: value)
            }
            let exported = try await first.settings(exportedKeys)
            // All but the hidden settings (biospath, and keys nothing reads).
            #expect(exported.count == exportedKeys.count && exported["biospath"] == nil
                    && exported["TIMERFIX"] == nil && keys.count > exported.count)
            let text = SettingsFile.export(exportedKeys.compactMap { key in
                exported[key].map { SettingsFile.Entry(key, $0) }
            }, for: kind)
            await first.stop()

            let second = EmulatorSession()
            try await second.start(configuration: configuration, kind: kind, audio: nil, paused: true)
            let before = try await second.settings(keys)
            let entries = try #require(SettingsFile.entries(in: text, for: kind))
            let plan = SettingsFile.plan(entries, current: before, for: kind)
            #expect(plan.unknown.isEmpty)
            #expect(plan.absent.isEmpty)
            #expect(Set(plan.settings.map(\.key)).isSuperset(of: ["clk_mult", "ExMemory", "SNDboard", "volume_F", "LCD_MODE"]))
            let outcome = await SettingsFile.apply(plan.settings, to: second)
            #expect(outcome.rejected.isEmpty, "\(outcome.rejected)")
            let after = try await second.settings(keys)
            for key in exportedKeys
            where !(EmulatorCore.settingInfo(key, kind: kind)?.isPath ?? false) && !SettingsFile.sharedFolderKeys.contains(key) {
                #expect(after[key] == exported[key], "\(key)")
            }

            // Values out of range or not among the choices.
            let bad = [SettingsFile.Entry("clk_mult", "4096"), SettingsFile.Entry("pc_model", "PC-88"),
                       SettingsFile.Entry("SampleHz", "12345"), SettingsFile.Entry("DIPswtch", "3e f3"),
                       SettingsFile.Entry("volume_F", "77")]
            let rejected = await SettingsFile.apply(bad, to: second)
            #expect(rejected.rejected.map(\.key) == ["clk_mult", "pc_model", "SampleHz", "DIPswtch"])
            #expect(rejected.applied == ["volume_F"])
            let unchanged = try await second.settings(["clk_mult", "pc_model", "SampleHz"])
            #expect(unchanged["clk_mult"] == "16" && unchanged["pc_model"] == after["pc_model"]
                    && unchanged["SampleHz"] == after["SampleHz"])
            await second.stop()
        }
    }
}
