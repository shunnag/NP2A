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
        /// An exported file reads back as it was written.
        @Test func exportReadsBack() throws {
            let entries = [SettingsFile.Entry("pc_model", "VX"), SettingsFile.Entry("clk_mult", "20"),
                           SettingsFile.Entry("fontfile", "/Users/a/フォント.bmp"), SettingsFile.Entry("DIPswtch", "3e f3 7b")]
            let text = SettingsFile.export(entries)
            #expect(text.hasPrefix("[NP2A]\n"))
            #expect(SettingsFile.entries(in: text) == entries)
            #expect(SettingsFile.decode(Data(text.utf8)) == text)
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
            let entries = try #require(SettingsFile.entries(in: text))
            #expect(entries == [SettingsFile.Entry("Windposx", "10"), SettingsFile.Entry("clk_mult", "16"),
                                SettingsFile.Entry("fontfile", "C:\\NP2\\フォント.bmp"),
                                SettingsFile.Entry("ExMemory", "13")])
            #expect(SettingsFile.entries(in: "[Other]\nclk_mult=4\n") == nil)
            #expect(SettingsFile.entries(in: "clk_mult=4\n") == nil)
        }

        /// The Unicode builds of NP2kai for Windows write UTF-16LE after a
        /// byte order mark (common/profile.c with OSLANG_UCS2); other ports
        /// write UTF-8 after one. np2.exe (PC-9801) writes [NekoProjectII].
        @Test func readsByteOrderMarks() throws {
            let text = "[NekoProjectII]\r\nclk_mult=8\r\nExMemory=1\r\n[NekoProject21]\r\nfontfile=C:\\フォント.bmp\r\nExMemory=7\r\n"
            let expected = [SettingsFile.Entry("clk_mult", "8"), SettingsFile.Entry("ExMemory", "7"),
                            SettingsFile.Entry("fontfile", "C:\\フォント.bmp")]
            var utf16LE = Data([0xff, 0xfe])
            utf16LE.append(try #require(text.data(using: .utf16LittleEndian)))
            var utf16BE = Data([0xfe, 0xff])
            utf16BE.append(try #require(text.data(using: .utf16BigEndian)))
            var utf8 = Data([0xef, 0xbb, 0xbf])
            utf8.append(Data(text.utf8))
            for data in [utf16LE, utf16BE, utf8] {
                let decoded = try #require(SettingsFile.decode(data))
                #expect(decoded == text)
                #expect(SettingsFile.entries(in: decoded) == expected)
            }
            // A mark left in the text does not hide the first section.
            #expect(SettingsFile.entries(in: "\u{FEFF}[NekoProject21]\nclk_mult=8\n") == [SettingsFile.Entry("clk_mult", "8")])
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
                                                            "fontfile": "", "HDD1FILE": ""])
            #expect(plan.settings == [SettingsFile.Entry("clk_mult", "16")])
            #expect(plan.paths == [SettingsFile.Entry("fontfile", "/fonts/font.bmp"),
                                   SettingsFile.Entry("HDD1FILE", "/disks/a.hdi")])
            #expect(plan.sharedFolder == ["use_hdrv", "hdrv_acc", "hdrvroot"])
            #expect(plan.unknown == ["WINSNAP", "biospath"], "hidden keys are not imported")
            #expect(plan.preferences == [SettingsFile.Entry("Joy1_btn", "01 02 02 01"), SettingsFile.Entry("e_resume", "true")])
            #expect(plan.unchanged == ["ExMemory", "pc_model"])

            // The SoundFont is a path like the others: asked about, and set
            // only if the person agrees. Builds without MIDI output lack it.
            let soundFont = SettingsFile.plan([SettingsFile.Entry("sf2_file", "/sf/a.sf2")], current: ["sf2_file": ""])
            if EmulatorCore.hasFeature(.midi) {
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
                let plan = SettingsFile.plan(none, current: current)
                #expect(plan.sharedFolder.isEmpty)
                #expect(plan.unchanged == ["use_hdrv", "hdrvroot", "hdrv_acc"])
            }
            // The same folder and permissions (true and 1 alike): nothing to say.
            let same = [SettingsFile.Entry("use_hdrv", "1"), SettingsFile.Entry("hdrvroot", "/Users/me/PC98"),
                        SettingsFile.Entry("hdrv_acc", "3")]
            #expect(SettingsFile.plan(same, current: sharing).sharedFolder.isEmpty)
            // Another folder, or the same one with more access: mentioned, not set.
            let other = [SettingsFile.Entry("hdrvroot", "/Users/me/Other"), SettingsFile.Entry("hdrv_acc", "7")]
            #expect(SettingsFile.plan(other, current: sharing).sharedFolder == ["hdrvroot", "hdrv_acc"])
            let more = [SettingsFile.Entry("hdrvroot", "/Users/me/PC98"), SettingsFile.Entry("hdrv_acc", "7")]
            #expect(SettingsFile.plan(more, current: sharing).sharedFolder == ["hdrv_acc"])
        }

        /// Export writes every setting np2a.ini holds except the hidden ones,
        /// which are exactly biospath (the ROM folder replaces it) and the
        /// keys nothing in the core reads; pc9861_j among them: only NP2kai
        /// for Windows' jumper picture (d_serial.cpp) edits pc9861jmp, no
        /// emulation code reads it.
        @Test func exportsEveryKeyButTheHidden() {
            let keys = EmulatorCore.settingKeys
            let hidden = keys.filter { EmulatorCore.settingInfo($0)?.hidden ?? true }
            #expect(Set(hidden) == ["biospath", "CPUSPEED", "IDEMWAIT", "MEMCHKMX", "pc9861_j", "STATSAVE",
                                    "TIMERFIX", "USE_GPIB", "USE144FD", "USETHOOK"])
            #expect(SettingsFile.exportedKeys == keys.filter { !hidden.contains($0) })
            let text = SettingsFile.export(SettingsFile.exportedKeys.map { SettingsFile.Entry($0, "v") })
            for key in keys {
                #expect(text.contains("\n\(key)=v\n") == !hidden.contains(key), "\(key)")
            }
        }

        /// The Windows keys NP2A keeps as preferences, as Windows writes them.
        @Test func importedPreferences() throws {
            let entries = try #require(SettingsFile.entries(in: "[NekoProject21]\njoy1_btn=01 02 06 05\nJoy1POVC=false\ne_resume=true\n"))
            #expect(entries.map(\.key) == ["Joy1_btn", "Joy1POVC", "e_resume"])
            let mapping = try #require(GamepadButtonMapping(rawValue: "01 02 06 05"))
            #expect(entries.map(SettingsFile.preference) == [.gamepadButtons(mapping), .gamepadDPad(false), .resume(true)])
            #expect(SettingsFile.preference(SettingsFile.Entry("Joy1_btn", "01 02 09 05")) == nil)
            #expect(SettingsFile.preference(SettingsFile.Entry("e_resume", "yes")) == nil)
            #expect(SettingsFile.preference(SettingsFile.Entry("clk_mult", "16")) == nil)
        }

        /// Through a running machine: what one exports, another imports to
        /// the same settings; values the core does not take are reported and
        /// leave the setting as it was.
        @Test func importsThroughTheCore() async throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let configuration = SessionTests.configuration(base: base)
            let keys = EmulatorCore.settingKeys

            let first = EmulatorSession()
            try await first.start(configuration: configuration, audio: nil, paused: true)
            for (key, value) in [("clk_mult", "16"), ("ExMemory", "7"), ("SNDboard", "68"), ("volume_F", "77"),
                                 ("LCD_MODE", "1"), ("DIPswtch", "3e f3 7b")] {
                try await first.setSetting(key, to: value)
            }
            let exported = try await first.settings(SettingsFile.exportedKeys)
            // All but the hidden settings (biospath, and keys nothing reads).
            #expect(exported.count == SettingsFile.exportedKeys.count && exported["biospath"] == nil
                    && exported["TIMERFIX"] == nil && keys.count > exported.count)
            let text = SettingsFile.export(SettingsFile.exportedKeys.compactMap { key in
                exported[key].map { SettingsFile.Entry(key, $0) }
            })
            await first.stop()

            let second = EmulatorSession()
            try await second.start(configuration: configuration, audio: nil, paused: true)
            let before = try await second.settings(keys)
            let entries = try #require(SettingsFile.entries(in: text))
            let plan = SettingsFile.plan(entries, current: before)
            #expect(plan.unknown.isEmpty)
            #expect(Set(plan.settings.map(\.key)).isSuperset(of: ["clk_mult", "ExMemory", "SNDboard", "volume_F", "LCD_MODE"]))
            let outcome = await SettingsFile.apply(plan.settings, to: second)
            #expect(outcome.rejected.isEmpty, "\(outcome.rejected)")
            let after = try await second.settings(keys)
            for key in SettingsFile.exportedKeys
            where !(EmulatorCore.settingInfo(key)?.isPath ?? false) && !SettingsFile.sharedFolderKeys.contains(key) {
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
