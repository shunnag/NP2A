//
// MachineSettings.swift: typed view of the core's settings (np2a.ini).
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

/// PC-98 models the core can emulate (pc_model).
public enum PC98Model: String, CaseIterable, Sendable, Codable {
    case vx = "VX"
    case vm = "VM"
    case epson = "EPSON"
}

/// Base clocks (clk_base).
public enum BaseClock: UInt32, CaseIterable, Sendable, Codable {
    /// 1.9968 MHz family (8, 16 MHz ...).
    case mhz2_0 = 1_996_800
    /// 2.4576 MHz family (10, 20 MHz ...).
    case mhz2_5 = 2_457_600
}

/// FPU emulation (FPU_TYPE).
public enum FPUType: UInt8, CaseIterable, Sendable, Codable {
    case softFloat = 0
    case dosBox = 1
    case dosBox2 = 2

    /// Whether this build of the core includes the emulation. NP2A compiles
    /// only Berkeley SoftFloat (SUPPORT_FPU_SOFTFLOAT3 in Package.swift); the
    /// core runs the DOSBox types with it (fpu_initialize in
    /// i386c/ia32/instructions/fpu.c).
    public var isAvailable: Bool { self == .softFloat }

    /// The types this build of the core includes.
    public static var available: [FPUType] { allCases.filter(\.isAvailable) }
}

/// Sound boards (SNDboard). Names are product names.
public struct SoundBoard: Sendable, Hashable, Identifiable {
    public var id: UInt8
    public var name: String

    public static let none = SoundBoard(id: 0x00, name: "")
    public static let all: [SoundBoard] = [
        .none,
        SoundBoard(id: 0x01, name: "PC-9801-14"),
        SoundBoard(id: 0x02, name: "PC-9801-26K"),
        SoundBoard(id: 0x04, name: "PC-9801-86"),
        SoundBoard(id: 0x06, name: "PC-9801-86 + 26K"),
        SoundBoard(id: 0x14, name: "PC-9801-86 + Chibi-oto (ADPCM)"),
        SoundBoard(id: 0x08, name: "PC-9801-118"),
        SoundBoard(id: 0x68, name: "PC-9801-86 + 118"),
        SoundBoard(id: 0x20, name: "Speak Board"),
        SoundBoard(id: 0x24, name: "PC-9801-86 + Speak Board"),
        SoundBoard(id: 0x40, name: "Spark Board"),
        SoundBoard(id: 0x22, name: "Little Orchestra L"),
        SoundBoard(id: 0x32, name: "Sound Orchestra"),
        SoundBoard(id: 0x82, name: "Sound Orchestra-V"),
        SoundBoard(id: 0x83, name: "Multimedia Orchestra"),
        SoundBoard(id: 0x70, name: "WaveStar"),
        SoundBoard(id: 0x80, name: "AMD-98"),
        SoundBoard(id: 0x60, name: "Mate-X PCM"),
        SoundBoard(id: 0x64, name: "PC-9801-86 + Mate-X PCM"),
        SoundBoard(id: 0x41, name: "Sound Blaster 16"),
        SoundBoard(id: 0x44, name: "PC-9801-86 + Sound Blaster 16"),
        SoundBoard(id: 0x45, name: "PC-9801-118 + Sound Blaster 16"),
        SoundBoard(id: 0x46, name: "PC-9801-86 + 118 + Sound Blaster 16"),
        SoundBoard(id: 0x43, name: "Mate-X PCM + Sound Blaster 16"),
        SoundBoard(id: 0x42, name: "PC-9801-86 + Mate-X PCM + Sound Blaster 16"),
        SoundBoard(id: 0x30, name: "PX1 (Spark Board x2)"),
        SoundBoard(id: 0x50, name: "PX2 (Spark Board x2 + 86)"),
    ]

    /// Whether the board needs the Sound Blaster 16 emulation (IDs 0x41-0x46).
    public var needsSoundBlaster16: Bool { (0x41...0x46).contains(id) }

    /// OPN-family sockets use the selectable FM and SSG engine. Standalone
    /// PCM, SB16, TMS3631 and AMD-98 boards have no OPN socket.
    public var hasOPN: Bool {
        ![0x00, 0x01, 0x41, 0x43, 0x60, 0x80].contains(id)
    }

    /// Whether a machine type's core can emulate the board.
    public func isAvailable(in kind: CoreKind) -> Bool {
        !needsSoundBlaster16 || EmulatorCore.hasFeature(.soundBlaster16, kind: kind)
    }
}

/// Type of an IDE unit (IDEnTYPE).
public enum IDEDeviceType: UInt8, CaseIterable, Sendable, Codable {
    case none = 0
    case hardDisk = 1
    case cdrom = 2
}

/// The settings the Settings window edits, read from and written to the
/// core's key/value settings (np2a.ini) of one machine type (kind). Some
/// take effect at once, the others at the next reset of the machine
/// (takesEffectAtReset). Keys the machine type's core lacks
/// (CoreCatalog.availability) are neither read nor written.
public struct MachineSettings: Sendable, Equatable {
    /// The machine type whose core the settings are for.
    public let kind: CoreKind

    // The values below are placeholders: MachineSettings(kind:) is the
    // core's defaults (CoreCatalog.defaults, np2a_setting_default), and
    // init(values:kind:) starts from them.
    public var model: PC98Model = .vx
    public var baseClock: BaseClock = .mhz2_5
    public var multiplier: UInt32 = 1
    /// Extended memory in MB (ExMemory).
    public var memoryMB = 0
    public var fpu: FPUType = .softFloat

    public var soundBoardID: UInt8 = 0
    /// 0...128 each.
    public var fmVolume = 0
    public var ssgVolume = 0
    public var adpcmVolume = 0
    public var pcmVolume = 0
    public var rhythmVolume = 0
    /// 0...3.
    public var beepVolume = 0
    public var sampleRate: UInt32 = 44_100
    /// Core mixing buffer in ms (Latencys).
    public var bufferMilliseconds = 0
    /// Choose fmgen for OPN chips. False selects ymfm-fix. Nil means only ymfm-fix is built.
    public var useFMGen: Bool?

    /// Skip every other line (classic scanline look).
    public var skipLine = false
    /// Brightness of the skipped lines (0...255).
    public var skipLight = 0
    /// LCD mode 0...3 (0: off).
    public var lcdMode = 0
    public var gamePort = false
    /// Types of the four IDE units.
    public var ideTypes: [IDEDeviceType] = [.none, .none, .none, .none]
    /// The other settings the Settings window edits (otherKeys), by key, as
    /// SettingValue.normalized formats them. Read and write them through the
    /// typed subscripts (self[bool: key] ...).
    public var other: [String: String] = [:]

    private static let pc9821Defaults = makeDefaults(.pc9821)
    private static let pc9801Defaults = makeDefaults(.pc9801)

    private static func makeDefaults(_ kind: CoreKind) -> MachineSettings {
        let catalog = CoreCatalog(kind)
        var settings = MachineSettings(placeholdersFor: kind)
        settings.read(Dictionary(uniqueKeysWithValues: catalog.machineSettingsKeys.compactMap { key in
            catalog.defaultValue(key).map { (key, $0) }
        }))
        return settings
    }

    /// A machine type's defaults, as on a machine started without np2a.ini
    /// (CoreCatalog.defaults).
    static func defaults(_ kind: CoreKind) -> MachineSettings {
        switch kind {
        case .pc9821: pc9821Defaults
        case .pc9801: pc9801Defaults
        }
    }

    /// The defaults of a machine type.
    public init(kind: CoreKind) {
        self = Self.defaults(kind)
    }

    private init(placeholdersFor kind: CoreKind) {
        self.kind = kind
    }

    /// The keys with properties of their own, in either machine type
    /// (CoreCatalog.machineSettingsKeys has those of one).
    public static let typedKeys: [String] = [
        "pc_model", "clk_base", "clk_mult", "ExMemory", "FPU_TYPE",
        "SNDboard", "volume_F", "volume_S", "volume_A", "volume_P", "volume_R", "BEEP_vol",
        "SampleHz", "Latencys", "USEFMGEN",
        "skipline", "skplight", "LCD_MODE", "GAMEPORT",
        "IDE1TYPE", "IDE2TYPE", "IDE3TYPE", "IDE4TYPE",
    ]

    /// Choices of the clock multiplier: the list of NP2kai for Windows's
    /// Configure dialog (s_mulval in windows/dialog/d_config.cpp).
    public static let multiplierChoices: [UInt32] = [
        1, 2, 4, 5, 6, 8, 10, 12, 16, 20, 24, 30, 32, 34, 36, 40, 42, 44, 46, 48, 50, 52, 54, 56,
        58, 60, 62, 64, 66, 68, 70, 72, 74, 76, 78, 80, 82, 84, 86, 88, 90, 100, 120, 140, 163, 180, 204,
    ]
    /// The sample rates the Settings window offers: every rate the core
    /// takes, as in NP2kai for Windows (s_nSamplingRate in
    /// windows/dialog/d_config.cpp). At
    /// 88200 Hz fmgen's clock ratio rounds down to 80 instead of 80.49, and
    /// its FM plays about 0.6 % (10 cents) flat.
    public static let sampleRateChoices: [UInt32] = [11_025, 22_050, 44_100, 48_000, 88_200, 96_000]

    /// Match PCCORE.realclock (a 32-bit frequency in Hz). Keep the requested
    /// value so changing back to the slower crystal can use its full range.
    public var effectiveMultiplier: UInt32 {
        min(max(multiplier, 1), 2048, UInt32.max / baseClock.rawValue)
    }

    /// CPU clock in MHz after a reset.
    public var cpuMHz: Double { Double(baseClock.rawValue) * Double(effectiveMultiplier) / 1_000_000 }

    public func multiplierChoices(rsProfile: Bool) -> [UInt32] {
        var choices = Self.multiplierChoices
        if rsProfile && kind == .pc9821 {
            // Include the multiple nearest 1 GHz for either oscillator.
            choices += [256, 320, 384, baseClock == .mhz2_5 ? 407 : 501, 512, 768]
        }
        if !choices.contains(multiplier) { choices.append(multiplier) }
        return choices.sorted()
    }

    /// Reads values of a machine type (missing or malformed ones keep their
    /// defaults; keys its core lacks are ignored).
    public init(values: [String: String], kind: CoreKind) {
        self = Self.defaults(kind)
        read(values)
    }

    /// Sets the fields whose keys values holds (malformed values are
    /// skipped).
    private mutating func read(_ values: [String: String]) {
        func int(_ key: String) -> Int? { values[key].flatMap { Int($0.trimmingCharacters(in: .whitespaces)) } }
        func hex(_ key: String) -> Int? { values[key].flatMap { Int($0.trimmingCharacters(in: .whitespaces), radix: 16) } }
        func bool(_ key: String) -> Bool? {
            switch values[key]?.lowercased() {
            case "true", "1", "yes", "on": true
            case "false", "0", "no", "off": false
            default: nil
            }
        }
        if let v = values["pc_model"], let m = PC98Model(rawValue: v.uppercased()) { model = m }
        if let v = int("clk_base"), let c = BaseClock(rawValue: UInt32(clamping: v)) { baseClock = c }
        if let v = int("clk_mult"), v > 0 { multiplier = UInt32(clamping: v) }
        if let v = int("ExMemory") { memoryMB = v }
        if let v = int("FPU_TYPE"), let f = FPUType(rawValue: UInt8(clamping: v)) { fpu = f }
        if let v = hex("SNDboard") { soundBoardID = UInt8(clamping: v) }
        if let v = int("volume_F") { fmVolume = v }
        if let v = int("volume_S") { ssgVolume = v }
        if let v = int("volume_A") { adpcmVolume = v }
        if let v = int("volume_P") { pcmVolume = v }
        if let v = int("volume_R") { rhythmVolume = v }
        if let v = int("BEEP_vol") { beepVolume = v }
        if let v = int("SampleHz"), v > 0 { sampleRate = UInt32(clamping: v) }
        if let v = int("Latencys") { bufferMilliseconds = v }
        if let v = bool("USEFMGEN") { useFMGen = v }
        if let v = bool("skipline") { skipLine = v }
        if let v = int("skplight") { skipLight = v }
        if let v = int("LCD_MODE") { lcdMode = v }
        if let v = bool("GAMEPORT") { gamePort = v }
        for i in 0..<4 {
            if let v = int("IDE\(i + 1)TYPE"), let t = IDEDeviceType(rawValue: UInt8(clamping: v)) {
                ideTypes[i] = t
            }
        }
        for key in CoreCatalog(kind).otherKeys {
            if let v = values[key] {
                other[key] = SettingValue.normalized(v, for: key)
            }
        }
    }

    /// The values supported by this core, in its formats.
    public var values: [String: String] {
        var v: [String: String] = [
            "pc_model": model.rawValue,
            "clk_base": String(baseClock.rawValue),
            "clk_mult": String(multiplier),
            "ExMemory": String(memoryMB),
            "FPU_TYPE": String(fpu.rawValue),
            "SNDboard": String(soundBoardID, radix: 16),
            "volume_F": String(fmVolume),
            "volume_S": String(ssgVolume),
            "volume_A": String(adpcmVolume),
            "volume_P": String(pcmVolume),
            "volume_R": String(rhythmVolume),
            "BEEP_vol": String(beepVolume),
            "SampleHz": String(sampleRate),
            "Latencys": String(bufferMilliseconds),
            "skipline": skipLine ? "true" : "false",
            "skplight": String(skipLight),
            "LCD_MODE": String(lcdMode),
            "GAMEPORT": gamePort ? "true" : "false",
        ]
        if let useFMGen {
            v["USEFMGEN"] = useFMGen ? "true" : "false"
        }
        for i in 0..<4 {
            v["IDE\(i + 1)TYPE"] = String(ideTypes[i].rawValue)
        }
        v.merge(other) { typed, _ in typed }
        let catalog = CoreCatalog(kind)
        return v.filter { catalog.has($0.key) || CoreCatalog.sharedInfo($0.key) == nil }
    }

    // MARK: Other settings

    /// A boolean setting (of otherKeys, or a typed key through its
    /// property: the Advanced pane edits some of those by key).
    public subscript(bool key: String) -> Bool {
        get { text(of: key) == "true" }
        set { setText(newValue ? "true" : "false", of: key) }
    }

    /// A number setting (decimal or hexadecimal in np2a.ini).
    public subscript(number key: String) -> Int {
        get { text(of: key).flatMap { SettingValue.number($0, for: key) } ?? 0 }
        set { setText(SettingValue.format(number: newValue, for: key), of: key) }
    }

    /// A byte list setting (DIP switches, wait clocks ...).
    public subscript(bytes key: String) -> [UInt8] {
        get { text(of: key).map(SettingValue.bytes) ?? [] }
        set { setText(SettingValue.format(bytes: newValue), of: key) }
    }

    /// A text setting.
    public subscript(text key: String) -> String {
        get { text(of: key) ?? "" }
        set { setText(newValue, of: key) }
    }

    /// The PC-9821 IDE controller needs DIP switch SW2-6 to be off
    /// (a set bit in the saved switch bank, pccore_set).
    public var ideEnabled: Bool {
        get {
            guard kind == .pc9821 else { return false }
            let bytes = self[bytes: "DIPswtch"]
            return bytes.count > 1 && bytes[1] & 0x20 != 0
        }
        set {
            var bytes = self[bytes: "DIPswtch"]
            guard kind == .pc9821, bytes.count > 1 else { return }
            bytes[1] = newValue ? bytes[1] | 0x20 : bytes[1] & ~0x20
            self[bytes: "DIPswtch"] = bytes
        }
    }

    /// DIP switch SW3-8 (DIPswtch byte 2, bit 7), which selects the V30
    /// (CoreCatalog.selectsV30). Setting it changes that bit alone; DIP
    /// switches without a third byte stay as they are.
    public var selectsV30: Bool {
        get { CoreCatalog.selectsV30(dipSwitches: self[bytes: "DIPswtch"]) }
        set {
            var bytes = self[bytes: "DIPswtch"]
            guard bytes.count > 2 else { return }
            bytes[2] = newValue ? bytes[2] | 0x80 : bytes[2] & ~0x80
            self[bytes: "DIPswtch"] = bytes
        }
    }

    private static let typedKeySet = Set(typedKeys)

    private func text(of key: String) -> String? {
        Self.typedKeySet.contains(key) ? values[key] : other[key]
    }

    private mutating func setText(_ text: String, of key: String) {
        if Self.typedKeySet.contains(key) {
            self[value: key] = text
        } else {
            other[key] = text
        }
    }

    /// The value of any key as text, typed or not (nil for a key this type
    /// does not hold).
    public subscript(value key: String) -> String? {
        get { values[key] }
        set {
            guard let newValue else { return }
            var v = values
            v[key] = newValue
            self = MachineSettings(values: v, kind: kind)
        }
    }

    /// Keys whose values differ from other's, with this value.
    public func changes(from other: MachineSettings) -> [(key: String, value: String)] {
        let mine = values
        let theirs = other.values
        return mine.keys.sorted().compactMap { key in
            mine[key] != theirs[key] ? (key, mine[key]!) : nil
        }
    }

    /// The keys of keys whose values differ from the machine type's
    /// defaults (keys its core lacks never do). Compared as this type
    /// formats them, so "04" and "4" are the same SNDboard. The Mac editor
    /// supplies the app's profile, while a bare core uses its own defaults.
    public func keysDifferingFromDefaults(_ keys: [String], using profile: MachineSettings? = nil) -> [String] {
        let mine = values
        let defaults = (profile ?? Self.defaults(kind)).values
        return keys.filter { mine[$0] != defaults[$0] }
    }

    /// These settings with the values of keys set to the machine type's
    /// defaults.
    public func restoringDefaults(of keys: [String], using profile: MachineSettings? = nil) -> MachineSettings {
        var mine = values
        let defaults = (profile ?? Self.defaults(kind)).values
        for key in keys {
            mine[key] = defaults[key]
        }
        return MachineSettings(values: mine, kind: kind)
    }

    /// Whether a change of key takes effect only at the next reset (an
    /// unknown key counts as one). The same in both machine types
    /// (CoreCatalog.sharedInfo).
    public static func takesEffectAtReset(_ key: String) -> Bool {
        CoreCatalog.sharedInfo(key)?.apply != .live
    }
}
