//
// SettingsTests.swift: the core's settings metadata, defaults, validation,
// apply timing, pending switches, CPU presets and calendar (API version 3).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

extension BootTests {
    @Suite struct SettingsTests {
        static func config(base: URL, load: Bool = false) -> EmulatorConfiguration {
            var configuration = EmulatorConfiguration(baseDirectory: base)
            configuration.deterministic = true
            configuration.loadSettings = load
            return configuration
        }

        /// Parses a number setting's INI text.
        static func number(_ text: String, _ info: SettingInfo) -> UInt64? {
            info.kind == .hex ? UInt64(text, radix: 16) : UInt64(text)
        }

        static func format(_ value: UInt64, _ info: SettingInfo) -> String {
            info.kind == .hex ? String(format: "%0\(info.size * 2)llx", value) : String(value)
        }

        static func inRange(_ value: UInt64, _ info: SettingInfo) -> Bool {
            (info.minimum <= 0 || value >= UInt64(info.minimum)) && value <= info.maximum
                && (info.choices.isEmpty || info.choices.contains(value))
        }

        /// A valid value other than current, from the metadata.
        static func otherValue(key: String, current: String, info: SettingInfo, base: URL) -> String {
            switch info.kind {
            case .bool:
                return current == "true" ? "false" : "true"
            case .string:
                if key == "pc_model" { return current == "VM" ? "VX" : "VM" }
                if info.isPath { return base.appending(path: "missing-\(key)").path }
                return current == "x" ? "y" : "x"
            case .signed:
                return current == "0" ? "1" : "0"
            case .bytes:
                let lo = UInt64(max(info.minimum, 0))
                let elements = current.split(separator: " ").map { UInt64($0, radix: 16) ?? 0 }
                return elements.map { $0 == lo ? lo + 1 : lo }
                    .map { String(format: "%02x", $0) }.joined(separator: " ")
            case .unsigned, .hex:
                let now = number(current, info)
                let candidates = info.choices.isEmpty
                    ? [UInt64(max(info.minimum, 0)), UInt64(max(info.minimum, 0)) + 1, info.maximum]
                    : info.choices
                let value = candidates.first { $0 != now && inRange($0, info) } ?? 0
                return format(value, info)
            }
        }

        /// The Windows key mapping committed in Docs/settings-map.tsv.
        static func settingsMap() throws -> [[String]] {
            let root = URL(fileURLWithPath: #filePath)
                .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
            let text = try String(contentsOf: root.appending(path: "Docs/settings-map.tsv"), encoding: .utf8)
            return text.split(separator: "\n").dropFirst().map { $0.split(separator: "\t", omittingEmptySubsequences: false).map(String.init) }
        }

        static let rsKeys = ["rs_cpus", "rs_apic", "rs_v2", "rs_nd2", "USENP2ST", "rs_clip", "rs_joy", "usehdrvn"]

        /// Each machine type's table (the PC-9801 one's count and its
        /// differences: pc9801TableFollowsThePC9821One).
        @Test(arguments: CoreKind.allCases) func everyKeyHasMetadata(kind: CoreKind) throws {
            let keys = EmulatorCore.settingKeys(kind: kind)
            let catalog = CoreCatalog(kind)
            #expect(Set(keys).count == keys.count)
            if kind == .pc9821 {
                let new = ["USE_BIOS", "BIOSIOEM", "MODELNUM", "cpu_fxcx", "USEPEGCP", "USECDECC", "CDDTSKIP",
                           "GDCWOVRG", "VSIRQEND", "KEY_MODE", "XSHIFT", "PCI_ROM", "FONT_ROM", "GPIB_ROM", "SND_ROM", "SCSI_ROM"]
                #expect(Set(new).isSubset(of: keys))
                #expect(keys.count == 170 + (catalog.hasFeature(.rs) ? Self.rsKeys.count : 0) - (catalog.hasFeature(.soundBlaster16) ? 0 : 4)
                        - (catalog.hasFeature(.fmgen) ? 0 : 1) - (catalog.hasFeature(.midi) ? 0 : 5))
            }
            for key in Self.rsKeys {
                #expect(keys.contains(key) == catalog.hasFeature(.rs), "\(key)")
            }
            #expect(!keys.contains("CD_ASYNC"))
            #expect(keys.contains("optsb16p") == catalog.hasFeature(.soundBlaster16))
            #expect(keys.contains("USEFMGEN") == catalog.hasFeature(.fmgen))
            #expect(keys.contains("sf2_file") == catalog.hasFeature(.midi))
            for key in keys {
                let info = try #require(EmulatorCore.settingInfo(key, kind: kind), "\(key)")
                #expect(info.size > 0, "\(key)")
                if info.kind != .string {
                    #expect(info.minimum <= 0 || UInt64(info.minimum) <= info.maximum, "\(key)")
                }
                if info.kind == .bool { #expect(info.minimum == 0 && info.maximum == 1, "\(key)") }
                if info.kind == .bytes { #expect(info.maximum <= 255, "\(key)") }
                #expect(info.choices.allSatisfy { Self.inRange($0, info) }, "\(key)")
            }
            #expect(EmulatorCore.settingInfo("NOSUCHKEY", kind: kind) == nil)
            #expect(EmulatorCore.settingDefault("NOSUCHKEY", kind: kind) == nil)

            // HIDDEN exactly where the settings map says hidden or dead.
            let map = try Self.settingsMap()
            var mapped: [String: String] = [:]
            for row in map where row.count >= 5 && row[3] != "-" {
                mapped[row[3]] = row[4]
            }
            for key in keys {
                let status = try #require(mapped[key], "\(key) is not in Docs/settings-map.tsv")
                let hidden = status == "hidden" || status.hasPrefix("dead")
                #expect(EmulatorCore.settingInfo(key, kind: kind)?.hidden == hidden, "\(key): \(status)")
            }
        }

        @Test(arguments: CoreKind.allCases) func defaultsAreTheFreshCoresValues(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let keys = EmulatorCore.settingKeys(kind: kind)
            var defaults: [String: String] = [:]
            do {
                let core = try EmulatorCore(configuration: Self.config(base: base), kind: kind)
                for key in keys {
                    let value = try #require(core.setting(key))
                    let defaultValue = try #require(EmulatorCore.settingDefault(key, kind: kind))
                    #expect(value == defaultValue, "\(key): \(value), default \(defaultValue)")
                    defaults[key] = defaultValue
                    // Defaults lie within their own ranges.
                    let info = try #require(EmulatorCore.settingInfo(key, kind: kind))
                    switch info.kind {
                    case .unsigned, .hex:
                        let n = try #require(Self.number(defaultValue, info), "\(key)")
                        #expect(Self.inRange(n, info), "\(key): default \(defaultValue)")
                    case .bytes:
                        for element in defaultValue.split(separator: " ") {
                            let n = try #require(UInt64(element, radix: 16))
                            #expect(Self.inRange(n, info), "\(key): default \(defaultValue)")
                        }
                    default:
                        break
                    }
                }
                // The known differences (design §5.3): extended memory, the
                // system I/O mask, no IDE in the PC-9801 machine.
                #expect(defaults["ExMemory"] == (kind == .pc9821 ? "32" : "13"))
                #expect(defaults["Latencys"] == "93")
                #expect(defaults["BEEP_vol"] == "2")
                #expect(defaults["IDE2TYPE"] == (kind == .pc9821 ? "2" : nil))
                #expect(defaults["SYSIOMSK"] == (kind == .pc9821 ? "00d1" : "ff00"))
                #expect(defaults["USEPEGCP"] == "true")
                #expect(defaults["VSIRQEND"] == "false")
                #expect(defaults["SampleHz"] == "44100")
                #expect(defaults["pc_model"] == "VX")

                // Sets, a save and a reset do not move the defaults.
                try core.setSetting("ExMemory", to: kind == .pc9821 ? "64" : "7")
                try core.setSetting("BEEP_vol", to: "0")
                try core.setSetting("DIPswtch", to: "3e f3 7b")
                try core.saveSettings()
                core.reset()
                core.run(frames: 10)
                for key in keys {
                    #expect(EmulatorCore.settingDefault(key, kind: kind) == defaults[key], "\(key)")
                }
            }
            // And without a core.
            for key in keys {
                #expect(EmulatorCore.settingDefault(key, kind: kind) == defaults[key], "\(key)")
            }
        }

        @Test(arguments: CoreKind.allCases) func everyVisibleSettingRoundTrips(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            var expected: [String: String] = [:]
            do {
                let core = try EmulatorCore(configuration: Self.config(base: base), kind: kind)
                for key in EmulatorCore.settingKeys(kind: kind) {
                    let info = try #require(EmulatorCore.settingInfo(key, kind: kind))
                    if info.hidden { continue }
                    let current = try #require(core.setting(key))
                    let other = Self.otherValue(key: key, current: current, info: info, base: base)
                    #expect(other != current, "\(key)")
                    try core.setSetting(key, to: other)
                    let stored = try #require(core.setting(key))
                    #expect(stored == other, "\(key): set \(other), got \(stored)")
                    expected[key] = stored
                }
                try core.saveSettings()
            }
            let core = try EmulatorCore(configuration: Self.config(base: base, load: true), kind: kind)
            for (key, value) in expected {
                #expect(core.setting(key) == value, "\(key) after a relaunch")
            }
        }

        @Test(arguments: CoreKind.allCases) func invalidValuesAreRejected(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try EmulatorCore(configuration: Self.config(base: base), kind: kind)
            func rejects(_ key: String, _ value: String) {
                let before = core.setting(key)
                #expect(throws: EmulatorError.invalidArgument, "\(key) = \"\(value)\"") {
                    try core.setSetting(key, to: value)
                }
                #expect(core.setting(key) == before, "\(key) changed by \"\(value)\"")
            }
            for key in EmulatorCore.settingKeys(kind: kind) {
                let info = try #require(EmulatorCore.settingInfo(key, kind: kind))
                switch info.kind {
                case .unsigned, .hex:
                    let fieldMax = info.size >= 8 ? UInt64.max : (UInt64(1) << (8 * UInt64(info.size))) - 1
                    if info.maximum < fieldMax {
                        rejects(key, Self.format(info.maximum + 1, info))
                    }
                    if info.minimum > 0 {
                        rejects(key, Self.format(UInt64(info.minimum) - 1, info))
                    }
                    if info.size < 8 {
                        rejects(key, Self.format(fieldMax, info) + "0")
                    }
                    if !info.choices.isEmpty, let missing = (0...UInt64(100)).first(where: { !info.choices.contains($0) }) {
                        rejects(key, Self.format(missing, info))
                    }
                    rejects(key, "-1")
                    rejects(key, "")
                    rejects(key, "garbage")
                case .signed:
                    rejects(key, "")
                    rejects(key, "1.5")
                    rejects(key, "99999999999999999999")
                case .bool:
                    rejects(key, "")
                    rejects(key, "maybe")
                case .bytes:
                    let ok = Array(repeating: String(format: "%02x", max(info.minimum, 0)), count: info.size)
                    rejects(key, ok.dropLast().joined(separator: " "))
                    rejects(key, (ok + ["00"]).joined(separator: " "))
                    rejects(key, (["100"] + ok.dropFirst()).joined(separator: " "))
                    if info.maximum < 255 {
                        rejects(key, ([String(format: "%02x", info.maximum + 1)] + ok.dropFirst()).joined(separator: " "))
                    }
                    rejects(key, "")
                    rejects(key, "zz")
                case .string:
                    rejects(key, String(repeating: "a", count: info.size + 1))
                }
            }
            rejects("pc_model", "PC-9821")
            rejects("SampleHz", "12345")
            rejects("clk_base", "2000000")
            rejects("NOSUCHKEY", "1")
            // Model names are stored in upper case.
            try core.setSetting("pc_model", to: "epson")
            #expect(core.setting("pc_model") == "EPSON")
        }

        @Test(arguments: CoreKind.allCases) func outOfRangeValuesInTheFileAreCorrected(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let ini = """
                [\(kind.settingsSection)]
                pc_model=PC-9821
                clk_base=12345
                clk_mult=0
                ExMemory=60000
                FPU_TYPE=9
                Latencys=5
                opt118dm=2
                VRAMwait=40 01 06 01 08 01
                KEY_MODE=7
                SampleHz=12345
                """
            try ini.write(to: base.appending(path: "np2a.ini"), atomically: true, encoding: .utf8)
            let core = try EmulatorCore(configuration: Self.config(base: base, load: true), kind: kind)
            #expect(core.setting("pc_model") == EmulatorCore.settingDefault("pc_model", kind: kind))
            #expect(core.setting("clk_base") == EmulatorCore.settingDefault("clk_base", kind: kind))
            #expect(core.setting("clk_mult") == "1")
            #expect(core.setting("ExMemory") == (kind == .pc9821 ? "4000" : "13"))
            #expect(core.setting("FPU_TYPE") == "2")
            #expect(core.setting("Latencys") == "20")
            #expect(core.setting("opt118dm") == EmulatorCore.settingDefault("opt118dm", kind: kind))
            #expect(core.setting("VRAMwait") == "20 01 06 01 08 01")
            #expect(core.setting("KEY_MODE") == "2")
            #expect(core.setting("SampleHz") == "44100")
        }

        @Test(arguments: CoreKind.allCases) func applyTiming(kind: CoreKind) throws {
            let catalog = CoreCatalog(kind)
            let live = ["volume_F", "volume_S", "volume_A", "volume_P", "volume_R", "BEEP_vol", "SND14vol",
                        "LCD_MODE", "BG_COLOR", "FG_COLOR", "skipline", "skplight", "uPD72020", "GDCWOVRG", "VSIRQEND",
                        "KEY_MODE", "XSHIFT", "DispSync", "Real_Pal", "RPal_tim", "btnRAPID", "btn_MODE",
                        "MS_RAPID", "SLOWMOUS", "calendar", "DAVOLUME", "CONSTTSC", "VRAMwait", "NBEEPOFS",
                        "keyrepeat_enable", "keyrepeat_delay", "keyrepeat_interval", "ANLG_JOY", "USECDECC",
                        "CDDTSKIP"]
            let reset = ["pc_model", "clk_base", "clk_mult", "ExMemory", "FPU_TYPE", "DIPswtch", "MEMswtch",
                         "SampleHz", "Latencys", "SNDboard", "GRCG_EGC", "color16b", "USEPEGCP", "xspeaker",
                         "GAMEPORT", "fontfile", "fontface", "Seek_Snd", "Seek_Vol", "WAB_ANSW", "IDE1TYPE",
                         "HDD1FILE", "SYSIOMSK", "cpu_fami", "CAL_VOFS", "USE_BIOS", "MODELNUM"]
            // (Keys the PC-9801 core lacks: IDE1TYPE, GAMEPORT, ANLG_JOY.)
            for key in live where catalog.has(key) { #expect(catalog.info(key)?.apply == .live, "\(key)") }
            for key in reset where catalog.has(key) { #expect(catalog.info(key)?.apply == .reset, "\(key)") }
            #expect(catalog.info("DIPswtch")?.guestOwned == true)
            #expect(catalog.info("HDD1FILE")?.isPath == true)
            // MIDI: the volume, the SoundFont and the modules apply at once;
            // the boards' switches stay reset-timed (they are latched at a
            // reset).
            for key in ["USEMPU98", "optMPU98", "optMPUAT", "USE_SMPU", "opt_SMPU", "SMPUMUTB"] {
                #expect(catalog.info(key)?.apply == .reset, "\(key)")
            }
            if catalog.hasFeature(.midi) {
                for key in ["volume_V", "sf2_file", "mpu98mod", "smpuAmod", "smpuBmod"] {
                    #expect(catalog.info(key)?.apply == .live, "\(key)")
                }
                #expect(catalog.info("sf2_file")?.isPath == true)
            }
        }

        /// Peak level of the left channel over frames.
        static func peak(_ core: EmulatorCore, frames: Int) -> Int {
            var buffer = [Int16](repeating: 0, count: 8192 * 2)
            var peak = 0
            var samples: [Int] = []
            for _ in 0..<frames {
                core.runFrame()
                while true {
                    let n = buffer.withUnsafeMutableBufferPointer {
                        EmulatorCore.pullAudio(into: $0.baseAddress!, frames: 8192)
                    }
                    for i in stride(from: 0, to: n * 2, by: 2) { samples.append(Int(buffer[i])) }
                    if n < 8192 { break }
                }
            }
            guard !samples.isEmpty else { return 0 }
            let mean = samples.reduce(0, +) / samples.count
            for s in samples { peak = max(peak, abs(s - mean)) }
            return peak
        }

        /// Live volume settings change the sound without a reset.
        @Test(arguments: ["BEEP_vol", "volume_F"], CoreKind.allCases)
        func liveVolumeTakesEffectAtOnce(key: String, kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let floppy = base.appending(path: "tone.hdm")
            if key == "BEEP_vol" {
                try TestDisks.writeBootFloppy(to: floppy, toneDivisor: TestDisks.toneDivisor(hz: 1000))
            } else {
                try TestDisks.writeBootFloppy(to: floppy, opnaWrites: TestDisks.fmTone(fnum: 0x49d, block: 5))
            }
            var configuration = Self.config(base: base)
            configuration.sampleRate = 44100
            let core = try EmulatorCore(configuration: configuration, kind: kind)
            try core.insertFloppy(drive: 0, url: floppy)
            core.reset()
            _ = Self.peak(core, frames: 300)
            let loud = Self.peak(core, frames: 40)
            #expect(loud > 500, "\(key): tone peak \(loud)")
            try core.setSetting(key, to: "0")
            _ = Self.peak(core, frames: 5)
            let quiet = Self.peak(core, frames: 40)
            #expect(quiet < loud / 20, "\(key) 0: peak \(quiet), before \(loud)")
            try core.setSetting(key, to: EmulatorCore.settingDefault(key, kind: kind)!)
            _ = Self.peak(core, frames: 5)
            let again = Self.peak(core, frames: 40)
            #expect(again > loud / 2, "\(key) back to default: peak \(again), before \(loud)")
        }

        /// DIP and memory switch edits survive saves until a reset applies
        /// them; after that the guest's own changes are saved again.
        @Test(arguments: CoreKind.allCases) func switchEditsStayPendingUntilReset(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let ini = base.appending(path: "np2a.ini")
            func saved(_ key: String) throws -> String? {
                let text = try String(contentsOf: ini, encoding: .utf8)
                return text.split(separator: "\n").first { $0.hasPrefix(key + "=") }.map { String($0.dropFirst(key.count + 1)) }
            }
            let mswAddress: UInt32 = 0xa3fe2
            func guestSwitches(_ core: EmulatorCore) throws -> String {
                let bytes = try core.readMemory(address: mswAddress, count: 8 * 4)
                return stride(from: 0, to: 32, by: 4).map { String(format: "%02x", bytes[$0]) }.joined(separator: " ")
            }
            let core = try EmulatorCore(configuration: Self.config(base: base), kind: kind)
            let dipEdit = "3e f3 7b"
            let mswEdit = "48 05 04 00 01 00 00 2e"
            #expect(core.setting("MEMswtch") != mswEdit)

            // With ITF_WORK off the BIOS writes its own memory switches at
            // boot: a guest change.
            try core.setSetting("ITF_WORK", to: "false")
            try core.setSetting("DIPswtch", to: dipEdit)
            try core.setSetting("MEMswtch", to: mswEdit)
            try core.saveSettings()
            #expect(try saved("DIPswtch") == dipEdit)
            #expect(try saved("MEMswtch") == mswEdit)
            core.run(frames: 30)
            try core.saveSettings()
            #expect(try saved("MEMswtch") == mswEdit, "an edit pending across frames")

            core.reset()
            #expect(try guestSwitches(core) == mswEdit)
            #expect(core.setting("DIPswtch") == dipEdit)
            #expect(core.setting("MEMswtch") == mswEdit)
            core.run(frames: 120)
            let guest = try guestSwitches(core)
            #expect(guest != mswEdit, "the BIOS did not write its memory switches")
            try core.saveSettings()
            #expect(try saved("MEMswtch") == guest, "the guest's change after the reset")

            // A new edit wins over the guest's values again.
            try core.setSetting("MEMswtch", to: mswEdit)
            core.run(frames: 5)
            try core.saveSettings()
            #expect(try saved("MEMswtch") == mswEdit)
            #expect(try guestSwitches(core) == guest)
        }

        @Test(arguments: CoreKind.allCases) func clockDisplayUsesTheEffectiveMultiplier(kind: CoreKind) {
            var settings = MachineSettings(kind: kind)
            settings.baseClock = .mhz2_5
            settings.multiplier = 0
            #expect(settings.effectiveMultiplier == 1)
            settings.multiplier = 81
            #expect(abs(settings.cpuMHz - 199.0656) < 0.0001)
            for requested: UInt32 in [1747, 1748, 2048] {
                settings.multiplier = requested
                #expect(settings.effectiveMultiplier == 1747)
                #expect(abs(settings.cpuMHz - 4293.4272) < 0.0001)
                #expect(settings.values["clk_mult"] == String(requested))
            }
            // Switching crystals must not discard the value entered in Advanced.
            settings.baseClock = .mhz2_0
            #expect(settings.effectiveMultiplier == 2048)
            #expect(abs(settings.cpuMHz - 4089.4464) < 0.0001)
            settings.multiplier = UInt32.max
            #expect(settings.effectiveMultiplier == 2048)
        }

        /// What the Settings window writes (MachineSettings) passes the
        /// core's validation, and the core's values parse back unchanged.
        @Test(arguments: CoreKind.allCases) func machineSettingsMatchTheCore(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try EmulatorCore(configuration: Self.config(base: base), kind: kind)
            let keys = CoreCatalog(kind).machineSettingsKeys
            #expect(keys.allSatisfy { core.setting($0) != nil })
            var values: [String: String] = [:]
            for key in keys { values[key] = core.setting(key) }
            let settings = MachineSettings(values: values, kind: kind)
            #expect(Set(settings.values.keys) == Set(keys), "only the machine type's keys are written")
            for (key, value) in settings.values {
                #expect(throws: Never.self, "\(key)=\(value)") { try core.setSetting(key, to: value) }
            }
            #expect(MachineSettings(values: Dictionary(uniqueKeysWithValues: keys.map { ($0, core.setting($0)!) }), kind: kind)
                    == settings)
        }

        /// Restore Defaults of each pane (SettingsPane, MachineSettings), in
        /// either machine type: every setting of the pane the machine type
        /// has, changed, returns to its default (the machine type's); no
        /// other setting changes, and the attached hard disk images stay.
        @Test(arguments: CoreKind.allCases) func restoreDefaultsPerPane(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let catalog = CoreCatalog(kind)
            let core = try EmulatorCore(configuration: Self.config(base: base), kind: kind)
            let image = base.appending(path: "disk.hdi")
            try EmulatorCore.createHardDisk(at: image, format: .hdi, sizeMB: 5)
            try core.setHardDisk(.ide(0), url: image)
            let imagePath = core.hardDiskPath(.ide(0))
            #expect(imagePath != nil)
            // An image on IDE #1, which Restore Defaults turns back into the
            // CD-ROM drive: the image path stays in np2a.ini. (The PC-9801
            // machine's second SASI unit is always a hard disk.)
            let image1 = base.appending(path: "disk1.hdi")
            try EmulatorCore.createHardDisk(at: image1, format: .hdi, sizeMB: 5)
            if kind == .pc9821 {
                let ide1Default = try #require(catalog.defaultValue("IDE2TYPE"))
                try core.setSetting("IDE2TYPE", to: "1")
                core.reset()
                try core.setHardDisk(.ide(1), url: image1)
                try core.setSetting("IDE2TYPE", to: ide1Default)
            } else {
                try core.setHardDisk(.ide(1), url: image1)
            }
            let image1Path = core.setting("HDD2FILE")
            #expect(image1Path?.isEmpty == false)

            // Another valid value for every setting a pane owns that the
            // machine type has.
            func keys(_ pane: SettingsPane) -> [String] { pane.coreKeys.filter(catalog.has) }
            var changed: [String: String] = [:]
            for pane in SettingsPane.allCases {
                for key in keys(pane) {
                    let value = try #require(catalog.defaultValue(key))
                    let alternative: String = try #require(SettingValue.alternative(to: value, for: key, kind: kind),
                                                           "\(pane): \(key)")
                    changed[key] = alternative
                }
            }
            let allKeys = catalog.keys
            func current() -> MachineSettings {
                MachineSettings(values: Dictionary(uniqueKeysWithValues: catalog.machineSettingsKeys.compactMap { key in
                    core.setting(key).map { (key, $0) }
                }), kind: kind)
            }
            #expect(current() == catalog.defaults)
            for pane in SettingsPane.allCases {
                for key in keys(pane) {
                    let value = try #require(changed[key], "\(pane): no test value for \(key)")
                    #expect(throws: Never.self, "\(key)=\(value)") { try core.setSetting(key, to: value) }
                }
                let edited = current()
                // Keys the machine type lacks never differ from its defaults.
                #expect(edited.keysDifferingFromDefaults(pane.coreKeys) == keys(pane), "\(pane)")
                #expect(pane.restoreTakesEffectAtReset(edited) == !pane.resetKeys.filter(catalog.has).isEmpty, "\(pane)")
                let before = Dictionary(uniqueKeysWithValues: allKeys.map { ($0, core.setting($0)) })

                let restored = edited.restoringDefaults(of: pane.coreKeys)
                let changes = restored.changes(from: edited)
                #expect(Set(changes.map(\.key)) == Set(keys(pane)), "\(pane)")
                for change in changes {
                    try core.setSetting(change.key, to: change.value)
                }
                #expect(current().keysDifferingFromDefaults(pane.coreKeys).isEmpty, "\(pane)")
                for key in allKeys {
                    if pane.coreKeys.contains(key) {
                        #expect(core.setting(key) == catalog.defaultValue(key), "\(pane): \(key)")
                    } else {
                        #expect(core.setting(key) == before[key], "\(pane) changed \(key)")
                    }
                }
                #expect(core.hardDiskPath(.ide(0)) == imagePath, "\(pane)")
                #expect(core.setting("HDD2FILE") == image1Path, "\(pane)")
            }
            #expect(current() == catalog.defaults)
        }

        /// The settings each pane owns are the ones Docs/settings-map.tsv
        /// lists for it (pane:<Pane>, advanced, or gated for the settings a
        /// pane shows disabled), less the disk image paths, which no pane
        /// restores.
        @Test func paneScopesMatchTheMap() throws {
            let rows = try Self.settingsMap()
            #expect(Set(SettingsPane.allCases.map(\.rawValue.capitalized))
                    == ["General", "Machine", "Display", "Sound", "Drives", "Input", "Devices", "Advanced"])
            for pane in SettingsPane.allCases {
                let status = pane == .advanced ? "advanced" : "pane:\(pane.rawValue.capitalized)"
                let mapped = rows.filter { $0[4] == status }.map { $0[3] }
                    .filter { $0 != "-" && CoreCatalog.sharedInfo($0) != nil && !DiskSlot.imagePathKeys.contains($0) }
                let gated = rows.filter { ($0[4].hasPrefix("gated:") || $0[4] == "planned:slice5") && pane.gatedKeys.contains($0[3]) }
                    .map { $0[3] }
                #expect(Set(gated) == Set(pane.gatedKeys.filter { CoreCatalog.sharedInfo($0) != nil }), "\(pane)")
                #expect(Set(mapped + gated) == Set(pane.coreKeys), "\(pane)")
                #expect(Set(pane.coreKeys).count == pane.coreKeys.count, "\(pane)")
            }
            #expect(SettingsPane.display.resetKeys.contains("USEPEGCP"))
            #expect(!SettingsPane.display.resetKeys.contains("skipline"))
            #expect(!SettingsPane.machine.resetKeys.contains("calendar"))
            #expect(SettingsPane.machine.resetKeys.contains("CAL_VOFS"))
            #expect(!SettingsPane.sound.resetKeys.contains("volume_F"))
            #expect(SettingsPane.sound.resetKeys.contains("SNDboard"))
            let preferenceKeys = SettingsPane.allCases.flatMap(\.preferenceKeys)
            #expect(Set(preferenceKeys).count == preferenceKeys.count)
            // The status bar is shown or hidden from the View menu; the
            // machine type is no pane's setting to restore.
            #expect(Set(preferenceKeys) == Set(AppPreferences.Key.allCases).subtracting([.showsStatusBar, .machineMode, .rsBackend]))
        }

        /// Every core setting NP2A shows belongs to exactly one pane: all but
        /// the hidden ones and the disk image paths. The Advanced pane also
        /// shows some settings of other panes, which those panes own.
        @Test func everySettingHasOnePane() {
            // The panes own keys of either machine type: the universe is the
            // PC-9821 core's table, which has every key.
            #expect(CoreCatalog.allKeys == EmulatorCore.settingKeys(kind: .pc9821))
            for key in CoreCatalog.allKeys {
                let info = CoreCatalog.sharedInfo(key)
                let owners = SettingsPane.allCases.filter { $0.coreKeys.contains(key) }
                if info?.hidden == true || DiskSlot.imagePathKeys.contains(key) {
                    #expect(owners.isEmpty, "\(key) is hidden or an image path but in \(owners)")
                } else {
                    #expect(owners.count == 1, "\(key) is in \(owners)")
                }
            }
            for kind in CoreKind.allCases {
                let catalog = CoreCatalog(kind)
                #expect(Set(catalog.machineSettingsKeys) == Set(SettingsPane.allCases.flatMap(\.coreKeys).filter(catalog.has)),
                        "\(kind)")
            }
            for key in SettingsPane.advancedAlsoShows {
                let owner = SettingsPane.owner(of: key)
                #expect(owner != nil && owner != .advanced, "\(key)")
            }
            for pane in SettingsPane.allCases {
                #expect(Set(pane.gatedKeys.filter { CoreCatalog.sharedInfo($0) != nil }).isSubset(of: pane.coreKeys), "\(pane)")
            }
        }

        /// The CPU type presets set the CPUID settings, which only the
        /// PC-9821 machine (the IA-32 core) reads: PC-9821 only.
        @Test func cpuPresets() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try EmulatorCore(configuration: Self.config(base: base), kind: .pc9821)
            let names = EmulatorCore.cpuPresets(kind: .pc9821)
            #expect(names.filter { $0 != "RS-CPU (IA-32)" }.count == 21)
            #expect(Set(names).count == names.count)
            #expect(names.first == "Intel 80386")
            #expect(names.last == "Neko Processor II")
            #expect(core.currentCPUPreset.map { names[$0] } == "Intel Pentium III")
            for index in names.indices {
                try core.applyCPUPreset(index)
                #expect(core.currentCPUPreset == index, "\(names[index])")
                // The values the app writes for the preset are the ones the
                // core sets, and match it without asking the core.
                let preset = try #require(EmulatorCore.cpuPresetSettings(index, kind: .pc9821))
                for key in SettingsPane.cpuPresetKeys {
                    if let value = preset[key] {
                        #expect(value == core.setting(key), "\(names[index]) \(key)")
                    } else {
                        #expect(key == "cpu_fxcx" && index == names.count - 1, "\(names[index]) \(key)")
                    }
                }
                let read = Dictionary(uniqueKeysWithValues: SettingsPane.cpuPresetKeys.compactMap { key in
                    core.setting(key).map { (key, $0) }
                })
                #expect(EmulatorCore.cpuPreset(matching: read, kind: .pc9821) == index, "\(names[index])")
            }
            #expect(EmulatorCore.cpuPresetSettings(names.count, kind: .pc9821) == nil)
            #expect(EmulatorCore.cpuPresetSettings(-1, kind: .pc9821) == nil)
            // The defaults match Pentium III without a core.
            let defaults = MachineSettings(kind: .pc9821)
            #expect(EmulatorCore.cpuPreset(matching: defaults.values, kind: .pc9821).map { names[$0] }
                    == "Intel Pentium III")
            var custom = defaults.values
            custom["cpu_step"] = "77"
            #expect(EmulatorCore.cpuPreset(matching: custom, kind: .pc9821) == nil)
            // Restore Defaults of the Machine pane brings the type back with
            // the values, with no core involved (the picker follows at once).
            var edited = defaults
            let i486 = try #require(names.firstIndex(of: "Intel i486DX"))
            for (key, value) in try #require(EmulatorCore.cpuPresetSettings(i486, kind: .pc9821)) {
                edited[value: key] = value
            }
            #expect(EmulatorCore.cpuPreset(matching: edited.values, kind: .pc9821) == i486)
            let restored = edited.restoringDefaults(of: SettingsPane.machine.coreKeys)
            #expect(EmulatorCore.cpuPreset(matching: restored.values, kind: .pc9821).map { names[$0] } == "Intel Pentium III")
            // Neko Processor II after a preset with SSE4A (cpu_fxcx nonzero).
            let phenom = try #require(names.firstIndex(of: "AMD K10 Phenom"))
            try core.applyCPUPreset(phenom)
            #expect(core.setting("cpu_fxcx") != "00000000")
            try core.applyCPUPreset(names.count - 1)
            #expect(core.currentCPUPreset == names.count - 1)
            try core.setSetting("cpu_step", to: "77")
            #expect(core.currentCPUPreset == nil)
            #expect(throws: EmulatorError.invalidArgument) { try core.applyCPUPreset(names.count) }
            // The preset takes effect at a reset and the machine still runs.
            try core.applyCPUPreset(0)
            core.reset()
            core.run(frames: 30)
            #expect(core.currentCPUPreset == 0)
        }

        @Test(arguments: CoreKind.allCases) func virtualCalendar(kind: CoreKind) throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let core = try EmulatorCore(configuration: Self.config(base: base), kind: kind)
            try core.setSetting("calendar", to: "false")
            #expect(core.setting("CAL_VOFS") == "0")
            let date = EmulatorDateTime(year: 2001, month: 2, day: 3, hour: 4, minute: 5, second: 6)
            try core.setCalendar(date)
            #expect(try core.calendar() == date)
            let offset = try #require(core.setting("CAL_VOFS"))
            #expect(offset != "0")
            // Real time: the guest sees the host's clock, the offset stays.
            try core.setSetting("calendar", to: "true")
            try core.setCalendar(EmulatorDateTime(year: 2030, month: 12, day: 31, hour: 23, minute: 59, second: 59))
            #expect(core.setting("CAL_VOFS") == offset)
            for bad in [EmulatorDateTime(year: 2001, month: 2, day: 29), EmulatorDateTime(year: 2080, month: 1, day: 1),
                        EmulatorDateTime(year: 1979, month: 12, day: 31), EmulatorDateTime(year: 2000, month: 13, day: 1),
                        EmulatorDateTime(year: 2000, month: 1, day: 1, hour: 24)] {
                #expect(throws: EmulatorError.invalidArgument, "\(bad)") { try core.setCalendar(bad) }
            }
            try core.setCalendar(EmulatorDateTime(year: 2000, month: 2, day: 29))
        }

        // MARK: The PC-9801 core's table

        /// The PC-9821 core's keys that the PC-9801 core's table leaves out:
        /// its np2cfg has no field for them (no IDE controller, game port,
        /// mode X or PCI).
        static let absentInPC9801 = Set([
            "HDD3FILE", "HDD4FILE", "IDE1TYPE", "IDE2TYPE", "IDE3TYPE", "IDE4TYPE", "IDE_BIOS", "AIDEBIOS",
            "IDEBADDR", "IDERWAIT", "IDEWWAIT", "IDEMWAIT", "GAMEPORT", "ANLG_JOY", "USEMODEX", "USE98PCI", "PCI_ROM",
            "PCI_PCMC", "P_BIOS32",
        ] + (EmulatorCore.hasFeature(.rs, kind: .pc9821) ? rsKeys : []))

        /// Keys only the PC-9821 core reads: the PC-9801 core flags them
        /// NP2A_SETTING_UNUSED_BY_CORE (each checked against the readers in
        /// the preprocessed i286 sources).
        static let pc9821Only: Set<String> = [
            "FPU_TYPE", "cpu_vend", "cpu_fami", "cpu_mode", "cpu_step", "cpu_feat", "cpu_f_ex", "cpu_bran",
            "cpu_brid", "cpu_fecx", "cpu_fxcx", "cpu_eflg", "MODELNUM", "CONSTTSC", "WINNTFIX", "SYSIOMSK",
            "USEMOVCS", "USECDECC", "CDDTSKIP", "DAVOLUME", "USEPEGCP",
        ]

        /// Keys only the PC-9801 core reads: the PC-9821 always has the EGC,
        /// 16 colours (io/crtc.c, io/gdc.c) and 1.44 MB floppy support
        /// (io/fdc.c sets support144 without reading USE144FD).
        static let pc9801Only: Set<String> = ["GRCG_EGC", "color16b", "USE144FD"]

        /// The PC-9801 core's table is the PC-9821 core's, in the same order,
        /// without the absent keys; the metadata agrees but for ExMemory's
        /// range and the flag of the keys only one of the cores reads. Of the
        /// keys both cores read, only ExMemory has another default (13 MB);
        /// so do SYSIOMSK and the CPUID keys, which only the PC-9821 core
        /// reads (pccore.c: CPU_FAMILY and the others, pccore_setdefault).
        @Test func pc9801TableFollowsThePC9821One() throws {
            let keys21 = EmulatorCore.settingKeys(kind: .pc9821)
            let keys98 = EmulatorCore.settingKeys(kind: .pc9801)
            let optional = (EmulatorCore.hasFeature(.soundBlaster16, kind: .pc9821) ? 0 : 4)
                + (EmulatorCore.hasFeature(.fmgen, kind: .pc9821) ? 0 : 1) + (EmulatorCore.hasFeature(.midi, kind: .pc9821) ? 0 : 5)
            #expect(!EmulatorCore.hasFeature(.rs, kind: .pc9801))
            for feature in CoreFeature.allCases where feature != .rs {
                #expect(EmulatorCore.hasFeature(feature, kind: .pc9801) == EmulatorCore.hasFeature(feature, kind: .pc9821))
            }
            #expect(keys21.count == keys98.count + Self.absentInPC9801.count)
            #expect(keys98.count == 151 - optional)
            #expect(Self.absentInPC9801.isSubset(of: keys21))
            #expect(keys98 == keys21.filter { !Self.absentInPC9801.contains($0) })
            for key in keys21 {
                let info21 = try #require(EmulatorCore.settingInfo(key, kind: .pc9821), "\(key)")
                #expect(info21.unusedByCore == Self.pc9801Only.contains(key), "\(key)")
                guard let info98 = EmulatorCore.settingInfo(key, kind: .pc9801) else {
                    #expect(Self.absentInPC9801.contains(key), "\(key)")
                    continue
                }
                #expect(info98.unusedByCore == Self.pc9821Only.contains(key), "\(key)")
                var expected = info21
                expected.unusedByCore = info98.unusedByCore
                if key == "ExMemory" {
                    expected.size = 1
                    expected.maximum = 13
                }
                #expect(info98 == expected, "\(key)")
            }
            var differences: [String: [String?]] = [:]
            for key in keys98 {
                let default21 = EmulatorCore.settingDefault(key, kind: .pc9821)
                let default98 = EmulatorCore.settingDefault(key, kind: .pc9801)
                #expect(default98 != nil, "\(key)")
                if default21 != default98 {
                    differences[key] = [default21, default98]
                }
            }
            #expect(differences.keys.filter { !Self.pc9821Only.contains($0) } == ["ExMemory"])
            #expect(differences["ExMemory"] == ["32", "13"])
            #expect(differences["SYSIOMSK"] == ["00d1", "ff00"])
            #expect(Set(differences.keys).subtracting(["ExMemory", "SYSIOMSK"])
                    == ["cpu_fami", "cpu_mode", "cpu_step", "cpu_feat"])
        }

        /// ExMemory past a core's limit: the PC-9821 core keeps 4000 at most,
        /// the PC-9801 core 13. Its field has 8 bits, and a value is capped
        /// before it is stored, never cut: 4000 and 60000 would be 160 and 96.
        /// Each core reads only its own section of np2a.ini.
        @Test func extendedMemoryIsCappedPerCore() throws {
            for value in ["4000", "60000"] {
                let base = try BootTests.makeBaseDirectory()
                defer { try? FileManager.default.removeItem(at: base) }
                let ini = "[NP2A]\nExMemory=\(value)\n\n[NP2A.PC9801]\nExMemory=\(value)\n"
                try ini.write(to: base.appending(path: "np2a.ini"), atomically: true, encoding: .utf8)
                for kind in CoreKind.allCases {
                    let core = try EmulatorCore(configuration: Self.config(base: base, load: true), kind: kind)
                    #expect(core.setting("ExMemory") == (kind == .pc9821 ? "4000" : "13"), "\(value), \(kind)")
                }
            }
            // np2a_config.memory_mb, and the size the BIOS reports (work
            // area 0401h, 128 KB units).
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            for (mb, expected) in [(256, 13), (4000, 13), (7, 7)] as [(UInt32, Int)] {
                var configuration = Self.config(base: base)
                configuration.memoryMB = mb
                let core = try EmulatorCore(configuration: configuration, kind: .pc9801)
                #expect(core.setting("ExMemory") == String(expected), "\(mb)")
                core.run(frames: 1)
                #expect(try core.readMemory(address: 0x401, count: 1) == [UInt8(expected * 8)], "\(mb)")
                try core.setSetting("ExMemory", to: "13")
                #expect(throws: EmulatorError.invalidArgument) { try core.setSetting("ExMemory", to: "14") }
            }
        }

        /// Docs/settings-map.tsv marks each NP2A key per machine type
        /// (columns pc9821 and pc9801) as the two cores' tables have it:
        /// live, unused (NP2A_SETTING_UNUSED_BY_CORE) or absent.
        @Test func settingsMapMarksEachMachineType() throws {
            let map = try Self.settingsMap()
            #expect(map.allSatisfy { $0.count == 8 })
            var marks: [String: [String]] = [:]
            for row in map where row.count == 8 {
                if row[3] == "-" {
                    #expect(row[6] == "-" && row[7] == "-", "\(row[1])")
                } else {
                    marks[row[3]] = [row[6], row[7]]
                }
            }
            for key in EmulatorCore.settingKeys(kind: .pc9821) {
                let mark = try #require(marks[key], "\(key) is not in Docs/settings-map.tsv")
                for (column, kind) in [CoreKind.pc9821, .pc9801].enumerated() {
                    let info = EmulatorCore.settingInfo(key, kind: kind)
                    let actual = info.map { $0.unusedByCore ? "unused" : "live" } ?? "absent"
                    #expect(mark[column] == actual, "\(key) in \(kind)")
                }
            }
        }
    }
}
