//
// LegacyDataTests.swift: data written by earlier NP2A builds.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

/// What NP2A built from commit 914cd4a wrote (before PreferenceStore, the
/// checks of np2a.ini and the resume file), read by this build. The
/// fixtures are what that build wrote, generated with it; the parts that
/// depend on the machine (bookmark data, image paths) are made at test time,
/// in that build's format.
extension BootTests {
    @Suite struct LegacyDataTests {
        /// The preferences as 914cd4a kept them in UserDefaults (its plist;
        /// every one set away from its default).
        static let preferencesPlist = """
            <?xml version="1.0" encoding="UTF-8"?>
            <!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
            <plist version="1.0">
            <dict>
                <key>NP2A.aspect</key>
                <string>fourByThree</string>
                <key>NP2A.clickToCapture</key>
                <false/>
                <key>NP2A.conversionKeys</key>
                <string>commandKeys</string>
                <key>NP2A.filter</key>
                <string>nearest</string>
                <key>NP2A.gamepadMode</key>
                <string>off</string>
                <key>NP2A.integerScalingInFullScreen</key>
                <true/>
                <key>NP2A.keyboardLayout</key>
                <string>jis</string>
                <key>NP2A.mouseSpeed</key>
                <real>1.5</real>
                <key>NP2A.muted</key>
                <true/>
                <key>NP2A.pauseWhenInactive</key>
                <true/>
                <key>NP2A.pauseWhenMinimized</key>
                <false/>
                <key>NP2A.remountFloppies</key>
                <false/>
                <key>NP2A.showsStatusBar</key>
                <false/>
                <key>NP2A.volume</key>
                <real>0.34999999999999998</real>
            </dict>
            </plist>
            """

        /// The Values 914cd4a's preferences read as: those it kept as
        /// written, the preferences added since at their defaults.
        static var expectedPreferences: AppPreferences.Values {
            var values = AppPreferences.Values()
            values.filter = .nearest
            values.aspect = .fourByThree
            values.integerScalingInFullScreen = true
            values.volume = 0.35
            values.isMuted = true
            values.pauseWhenInactive = true
            values.pauseWhenMinimized = false
            values.keyboardLayout = .jis
            values.conversionKeys = .commandKeys
            values.mouseSpeed = 1.5
            values.clickToCapture = false
            values.gamepadMode = .off
            values.remountFloppies = false
            values.showsStatusBar = false
            return values
        }

        @MainActor
        @Test func preferencesKeepTheirValues() throws {
            let plist = try PropertyListSerialization.propertyList(from: Data(Self.preferencesPlist.utf8), format: nil)
            let domain = try #require(plist as? [String: Any])
            #expect(domain.count == 14)
            let store = MemoryPreferenceStore()
            for (key, value) in domain {
                store.set(value, forKey: key)
            }
            #expect(AppPreferences(store: store).values == Self.expectedPreferences)
        }

        /// A bookmark entry as 914cd4a's DiskBookmark encoded it (JSONEncoder:
        /// slashes escaped), with bookmark data made as it made them.
        static func bookmarkJSON(_ url: URL, id: String, kind: String) throws -> String {
            let data = try url.bookmarkData(options: [.withSecurityScope], includingResourceValuesForKeys: nil,
                                            relativeTo: nil)
            let path = url.path.replacingOccurrences(of: "/", with: "\\/")
            return #"{"data":"\#(data.base64EncodedString().replacingOccurrences(of: "/", with: "\\/"))","name":"\#(url.lastPathComponent)","id":"\#(id)","path":"\#(path)","kind":"\#(kind)"}"#
        }

        /// 914cd4a kept a hard disk's bookmark (ide0) and the floppy in drive
        /// 1 (fdd0) under NP2A.mountedImages, and the recently used images
        /// under NP2A.recentImages: an image it had open must open again.
        @MainActor
        @Test func bookmarksStillOpenTheImages() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let hardDisk = base.appending(path: "legacy.hdi")
            try EmulatorCore.createHardDisk(at: hardDisk, format: .hdi, sizeMB: 5)
            let floppy = base.appending(path: "legacy.hdm")
            try TestDisks.writeBootFloppy(to: floppy)
            let mounted = try "{\"ide0\":" + Self.bookmarkJSON(hardDisk, id: "4CCC5C7B-E22D-400E-8B87-213D93C71EBD", kind: "hardDisk")
                + ",\"fdd0\":" + Self.bookmarkJSON(floppy, id: "CD5A575C-42A4-47D8-9CB7-59F6168F801B", kind: "floppy") + "}"
            let recents = try "[" + Self.bookmarkJSON(floppy, id: "F152CDD3-EE5C-4E5A-A004-F3C2C23E6D6C", kind: "floppy")
                + "," + Self.bookmarkJSON(hardDisk, id: "170814AB-0BD6-419B-9EE9-36F9C35F0E32", kind: "hardDisk") + "]"
            let store = MemoryPreferenceStore()
            store.set(Data(mounted.utf8), forKey: "NP2A.mountedImages")
            store.set(Data(recents.utf8), forKey: "NP2A.recentImages")

            let bookmarks = BookmarkStore(defaults: store)
            defer { bookmarks.endAllAccess() }
            #expect(bookmarks.recents.map(\.name) == ["legacy.hdm", "legacy.hdi"])
            #expect(bookmarks.recents.map(\.kind) == [.floppy, .hardDisk])
            #expect(bookmarks.mountedBookmark(.hardDisk(.ide(0)))?.path == hardDisk.path)
            let restored = bookmarks.restoreMounted()
            func same(_ url: URL?, _ expected: URL) -> Bool {
                url?.resolvingSymlinksInPath().path == expected.resolvingSymlinksInPath().path
            }
            #expect(restored.count == 2)
            #expect(same(restored[.hardDisk(.ide(0))], hardDisk))
            #expect(same(restored[.floppy(0)], floppy))
            for url in restored.values {
                #expect(FileManager.default.isReadableFile(atPath: url.path))
            }
            // Kept for the next launch.
            let reloaded = BookmarkStore(defaults: store)
            #expect(Set(reloaded.mounted.keys) == ["ide0", "fdd0"])
            #expect(reloaded.recents.count == 2)
        }

        /// np2a.ini as 914cd4a wrote it, with every setting its Settings
        /// window offered changed (an IDE hard disk at hardDisk).
        static func legacyIni(hardDisk: String) -> String {
            """
            [NP2A]
            pc_model=VM
            clk_base=1996800
            clk_mult=16
            DIPswtch=3e e3 7b
            MEMswtch=48 05 04 08 01 00 00 6e
            ExMemory=64
            ITF_WORK=true
            USERAM_D=false
            CPUSPEED=100
            FPU_TYPE=1
            cpu_vend=
            cpu_fami=6
            cpu_mode=7
            cpu_step=2
            cpu_feat=03888113
            cpu_f_ex=00000000
            cpu_bran=
            cpu_brid=ffffffff
            cpu_fecx=00000000
            cpu_eflg=00000000
            CONSTTSC=true
            TIMERFIX=true
            WINNTFIX=false
            SYSIOMSK=00d1
            MEMCHKMX=0
            memckspd=8
            USEMOVCS=false
            USETHOOK=false
            biospath=
            fontfile=
            fontface=
            HDD1FILE=\(hardDisk)
            HDD2FILE=
            HDD3FILE=
            HDD4FILE=
            IDE1TYPE=1
            IDE2TYPE=2
            IDE3TYPE=1
            IDE4TYPE=0
            IDE_BIOS=false
            AIDEBIOS=false
            IDEBADDR=d8
            IDERWAIT=0
            IDEWWAIT=0
            IDEMWAIT=0
            SCSIHDD0=
            SCSIHDD1=
            SCSIHDD2=
            SCSIHDD3=
            RASCSI92=false
            USE144FD=false
            FDDRIVE1=true
            FDDRIVE2=true
            FDDRIVE3=false
            FDDRIVE4=false
            Seek_Snd=false
            Seek_Vol=0
            use_hdrv=true
            hdrvroot=
            hdrv_acc=0
            SampleHz=48000
            Latencys=250
            SNDboard=68
            BEEP_vol=1
            xspeaker=false
            SBEEPLEN=0
            SBEEPADJ=false
            NBEEPOFS=false
            SND14vol=0c 0c 08 06 03 0c
            opt26BRD=d1
            opt86BRD=7f
            optSPBRD=d1
            optSPBVR=00
            optSPBVL=0
            optSPB_X=true
            USEMPU98=true
            optMPU98=82
            optMPUAT=false
            USE_SMPU=false
            opt_SMPU=82
            SMPUMUTB=false
            opt118io=0188
            opt118id=80
            opt118dm=3
            opt118if=12
            opt118ip=12
            opt118im=255
            opt118ro=0
            optwssid=70
            optwssdm=1
            optwssip=3
            optwsio=0188
            optwsdm=3
            optwsirq=12
            optwspnp=true
            optwspcm=true
            optsb16p=d2
            optsb16d=3
            optsb16i=5
            optsb16A=false
            volume_F=100
            volume_S=50
            volume_A=70
            volume_P=80
            volume_R=90
            DAVOLUME=128
            USEFMGEN=true
            GAMEPORT=false
            ANLG_JOY=false
            btnRAPID=false
            btn_MODE=false
            MS_RAPID=false
            SLOWMOUS=false
            keyrepeat_enable=false
            keyrepeat_delay=500
            keyrepeat_interval=50
            VRAMwait=01 01 06 01 08 01
            DispSync=true
            Real_Pal=false
            RPal_tim=32
            uPD72020=false
            GRCG_EGC=2
            color16b=true
            skipline=true
            skplight=128
            LCD_MODE=1
            BG_COLOR=00000000
            FG_COLOR=00ffffff
            WAB_ANSW=1
            USE_CLGD=true
            CLGDTYPE=005b
            CLGDFCUR=false
            GDMELOFS=0
            GANBBSEX=true
            USEMODEX=false
            pc9861_e=false
            pc9861_s=17 04 17
            pc9861_j=0c 0c 02 10 3f 3f
            USE_GPIB=false
            GPIB_IRQ=12
            GPIBMODE=1
            GPIBADDR=0
            GPIBEXIO=0
            USE98PCI=false
            PCI_PCMC=0
            P_BIOS32=false
            calendar=false
            CAL_VOFS=0
            STATSAVE=false
            """
        }

        /// key=value lines of an ini file, in order.
        static func entries(_ ini: String) -> [(key: String, value: String)] {
            ini.split(whereSeparator: \.isNewline).compactMap { line in
                guard !line.hasPrefix("["), let equals = line.firstIndex(of: "=") else { return nil }
                return (String(line[..<equals]), String(line[line.index(after: equals)...]))
            }
        }

        /// Every value 914cd4a wrote reads back unchanged (the checks of
        /// np2a.ini added since correct none of them), and its hard disk
        /// opens.
        @Test func iniReadsBackUnchanged() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let hardDisk = base.appending(path: "legacy.hdi")
            try EmulatorCore.createHardDisk(at: hardDisk, format: .hdi, sizeMB: 5)
            let ini = Self.legacyIni(hardDisk: hardDisk.path)
            try ini.write(to: base.appending(path: "np2a.ini"), atomically: true, encoding: .utf8)
            let core = try EmulatorCore(configuration: SettingsTests.config(base: base, load: true))
            let entries = Self.entries(ini)
            #expect(entries.count == 149)
            // Keys of boards left out of this build (NP2A_SB16=0,
            // NP2A_FMGEN=0) are not settings here.
            let absent = entries.map(\.key).filter { EmulatorCore.settingInfo($0) == nil }
            #expect(Set(absent).isSubset(of: ["optsb16p", "optsb16d", "optsb16i", "optsb16A", "USEFMGEN"]))
            for (key, value) in entries where !absent.contains(key) {
                #expect(core.setting(key) == value, "\(key)")
            }
            #expect(core.hardDiskPath(.ide(0)) == hardDisk.path)
            core.reset()
            var messages: [String] = []
            while let message = core.pollMessage() {
                messages.append("\(message)")
            }
            #expect(messages.isEmpty, "\(messages)")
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
            #expect(core.setting("pc_model") == EmulatorCore.settingDefault("pc_model"))
            #expect(core.setting("clk_base") == EmulatorCore.settingDefault("clk_base"))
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

        /// The PC-9801 core keeps its settings in section [NP2A.PC9801] of
        /// the same np2a.ini: it reads nothing from [NP2A], and its save
        /// leaves the file 914cd4a wrote byte for byte, with its own section
        /// added at the end. The PC-9821 core then reads [NP2A] as before,
        /// and its save leaves [NP2A.PC9801] byte for byte. Keys only the
        /// other core reads (cpu_fami, FPU_TYPE) round-trip all the same.
        @Test func machineTypesKeepTheirOwnSections() throws {
            let base = try BootTests.makeBaseDirectory()
            defer { try? FileManager.default.removeItem(at: base) }
            let hardDisk = base.appending(path: "legacy.hdi")
            try EmulatorCore.createHardDisk(at: hardDisk, format: .hdi, sizeMB: 5)
            let ini = base.appending(path: "np2a.ini")
            // As 914cd4a wrote it: every line ends with a line feed.
            let legacy = Data((Self.legacyIni(hardDisk: hardDisk.path) + "\n").utf8)
            try legacy.write(to: ini)
            let legacyEntries = Self.entries(Self.legacyIni(hardDisk: hardDisk.path))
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
            #expect(after98.starts(with: legacy))
            let sections98 = Self.sections(String(decoding: after98, as: UTF8.self))
            #expect(sections98.map(\.name) == ["NP2A", "NP2A.PC9801"])
            let written98 = Self.entries(try #require(sections98.last).text)
            #expect(written98.map(\.key) == EmulatorCore.settingKeys(kind: .pc9801))
            for (key, value) in own98 {
                #expect(written98.first { $0.key == key }?.value == value, "\(key)")
            }

            do {
                let core = try EmulatorCore(configuration: SettingsTests.config(base: base, load: true), kind: .pc9821)
                for (key, value) in legacyEntries where EmulatorCore.settingInfo(key) != nil {
                    #expect(core.setting(key) == value, "\(key)")
                }
                try core.setSetting("clk_mult", to: "12")
                try core.saveSettings()
            }
            let sections21 = Self.sections(String(decoding: try Data(contentsOf: ini), as: UTF8.self))
            #expect(sections21.map(\.name) == ["NP2A", "NP2A.PC9801"])
            #expect(sections21.last?.text == sections98.last?.text)
            let written21 = Self.entries(try #require(sections21.first).text)
            for (key, value) in legacyEntries where EmulatorCore.settingInfo(key) != nil {
                #expect(written21.first { $0.key == key }?.value == (key == "clk_mult" ? "12" : value), "\(key)")
            }

            let core = try EmulatorCore(configuration: SettingsTests.config(base: base, load: true), kind: .pc9801)
            for (key, value) in own98 {
                #expect(core.setting(key) == value, "\(key)")
            }
        }

        /// A resume record of 6f7c866 (version 2, before the tracker kept
        /// the images it could not open) still reads.
        @Test func resetTrackerOfEarlierRecordsReads() throws {
            let json = #"{"baseline":{"clk_mult":"16"},"baselineImages":{"ide0":"\/x\/a.hdi"},"guestEdits":{},"isStarted":true}"#
            let tracker = try JSONDecoder().decode(ResetTracker.self, from: Data(json.utf8))
            #expect(tracker.isStarted)
            #expect(tracker.baselineImages == ["ide0": "/x/a.hdi"])
            #expect(tracker.unopenedImages == nil)
        }
    }
}
