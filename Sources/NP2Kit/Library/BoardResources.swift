//
// BoardResources.swift: the I/O ports, interrupts and DMA channels of the
// boards a configuration enables, and where two of them meet.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//
// How the core gives the boards their resources, from upstream NP2kai:
// sound/fmboard.c (fmboard_reset: the boards each SNDboard value resets),
// cbus/board86.c (board86_reset, board86_bind), cbus/boardx2.c
// (boardx2_reset, boardx2_bind: the 86 + 26K pair), cbus/boardspb.c,
// cbus/board118.c (board118_reset: the 86 + 118 pair), cbus/cs4231io.c
// (cs4231io_reset), cbus/boardsb16.c (boardsb16_reset), cbus/mpu98ii.c and
// cbus/smpu98.c (the *_reset functions and mpuirqnum). Upstream's
// LICENSES/LICENSE.TXT covers them (THIRD-PARTY-NOTICES.md).
//

/// A resource a board takes on the C-bus.
public enum BoardResource: Hashable, Sendable {
    /// The board's base I/O port (the FM sound chip's for sound boards,
    /// the data port for MIDI boards).
    case ioPort(Int)
    /// An interrupt, as an IRQ number (BoardChoices.interruptName names it).
    case interrupt(Int)
    case dma(Int)
}

/// The boards whose resources can meet.
public enum ExpansionBoard: String, CaseIterable, Sendable {
    case pc9801_86, pc9801_26K, speakBoard, pc9801_118, mateXPCM, soundBlaster16, mpuPC98II, sMPU

    /// Product name (not localised).
    public var name: String {
        switch self {
        case .pc9801_86: "PC-9801-86"
        case .pc9801_26K: "PC-9801-26K"
        case .speakBoard: "Speak Board"
        case .pc9801_118: "PC-9801-118"
        case .mateXPCM: "Mate-X PCM"
        case .soundBlaster16: "Sound Blaster 16"
        case .mpuPC98II: "MPU-PC98II"
        case .sMPU: "S-MPU"
        }
    }

    /// A MIDI board (Settings > Devices) rather than part of the sound
    /// board (Settings > Sound).
    public var isMIDIBoard: Bool { self == .mpuPC98II || self == .sMPU }
}

/// Something about the resources of the enabled boards worth knowing.
public struct BoardResourceNote: Hashable, Sendable {
    public enum Kind: Hashable, Sendable {
        /// The boards all use the resource: software may not find or drive
        /// one of them. Upstream does not resolve it.
        case shared
        /// The core gives the first board another resource than its
        /// settings say, because the second board has it (upstream's own
        /// rule for this pair).
        case moved(to: BoardResource)
    }

    public var kind: Kind
    public var resource: BoardResource
    public var boards: [ExpansionBoard]

    public init(kind: Kind, resource: BoardResource, boards: [ExpansionBoard]) {
        self.kind = kind
        self.resource = resource
        self.boards = boards
    }
}

public enum BoardResources {
    /// One board's use of a resource.
    public struct Use: Hashable, Sendable {
        public var board: ExpansionBoard
        public var resource: BoardResource
    }

    /// IRQ of the PC-9801-86's and the 26K's interrupt bits as opna_timer
    /// takes them (bits 6-7): INT0, INT6, INT41, INT5 (irq86table in
    /// board118.c and cs4231io.c).
    private static let opnaIRQ: [Int] = [3, 13, 10, 12]
    /// IRQ of the MIDI boards' switches (mpuirqnum).
    private static let mpuIRQ: [Int] = [3, 5, 6, 12]

    /// The resources the enabled boards use, with the core's own moves
    /// applied, and the moves.
    public static func uses(_ values: [String: String]) -> (uses: [Use], moved: [BoardResourceNote]) {
        func number(_ key: String) -> Int? {
            values[key].flatMap { SettingValue.number($0, for: key) }
        }
        func flag(_ key: String) -> Bool {
            guard let value = values[key]?.lowercased() else { return false }
            return value == "true" || value == "1"
        }
        var uses: [Use] = []
        var moved: [BoardResourceNote] = []
        func use(_ board: ExpansionBoard, _ resource: BoardResource?) {
            if let resource { uses.append(Use(board: board, resource: resource)) }
        }
        let sound = number("SNDboard") ?? 0
        let has86 = [0x04, 0x14, 0x06, 0x68, 0x24, 0x64, 0x44, 0x46, 0x42].contains(sound)
        let hasWSS = [0x60, 0x64, 0x43, 0x42].contains(sound)
        let hasSB16 = [0x41, 0x44, 0x45, 0x46, 0x43, 0x42].contains(sound)

        // PC-9801-86: bit 0 the port, bit 4 the interrupt on, bits 2-3 which
        // (board86_reset).
        let opt86 = number("opt86BRD") ?? 0
        let (port86, irq86) = pc9801_86(opt86)
        let irq86On = opt86 & 0x10 != 0
        if has86 {
            // With the 26K the pair sits at 0188h and 0088h whatever the
            // switches say (boardx2_bind).
            use(.pc9801_86, .ioPort(sound == 0x06 ? 0x188 : port86))
            if irq86On { use(.pc9801_86, .interrupt(irq86)) }
        }
        if sound == 0x06, let opt26 = number("opt26BRD") {
            use(.pc9801_26K, .ioPort(0x088))
            // boardx2_reset: the 26K takes INT41 if it has INT5 and the 86
            // does too, else INT5.
            var irq26 = opnaIRQ[(opt26 & 0xc0) >> 6]
            if irq86On && irq26 == irq86 {
                let other = irq26 == 12 ? 10 : 12
                moved.append(BoardResourceNote(kind: .moved(to: .interrupt(other)), resource: .interrupt(irq26),
                                               boards: [.pc9801_26K, .pc9801_86]))
                irq26 = other
            }
            use(.pc9801_26K, .interrupt(irq26))
        }
        if sound == 0x24, let spb = number("optSPBRD") {
            // boardspb_reset: no moves.
            use(.speakBoard, .ioPort(spb & 0x10 != 0 ? 0x188 : 0x088))
            use(.speakBoard, .interrupt(opnaIRQ[(spb & 0xc0) >> 6]))
        }
        if let board = board118(values) {
            // The moves away from the 86 (board118): its port, and its PCM
            // interrupt when it is the 86's.
            if board.withPC9801_86 {
                let set = (port: number("opt118io") ?? 0x188, pcm: number("opt118ip") ?? 12)
                if board.ioPort != set.port {
                    moved.append(BoardResourceNote(kind: .moved(to: .ioPort(board.ioPort)), resource: .ioPort(set.port),
                                                   boards: [.pc9801_118, .pc9801_86]))
                }
                if set.pcm == irq86, let pcm = board.pcmInterrupt {
                    moved.append(BoardResourceNote(kind: .moved(to: .interrupt(pcm)), resource: .interrupt(set.pcm),
                                                   boards: [.pc9801_118, .pc9801_86]))
                }
            }
            use(.pc9801_118, .ioPort(board.ioPort))
            use(.pc9801_118, board.pcmInterrupt.map { .interrupt($0) })
            if board.fmInterrupt != board.pcmInterrupt { use(.pc9801_118, board.fmInterrupt.map { .interrupt($0) }) }
            use(.pc9801_118, number("opt118dm").map { .dma($0) })
        }
        if hasWSS {
            use(.mateXPCM, number("optwssip").flatMap(cs4231IRQ).map { .interrupt($0) })
            use(.mateXPCM, number("optwssdm").map { .dma($0) })
        }
        if hasSB16 {
            use(.soundBlaster16, number("optsb16i").map { .interrupt($0) })
            use(.soundBlaster16, number("optsb16d").map { .dma($0) })
        }
        // The MIDI boards: bits 4-7 the port (C0D0h + n x 400h), bits 0-1
        // the interrupt (mpu98ii_reset, smpu98_reset).
        for (enabled, option, board) in [("USEMPU98", "optMPU98", ExpansionBoard.mpuPC98II),
                                         ("USE_SMPU", "opt_SMPU", .sMPU)] where flag(enabled) {
            guard let opt = number(option) else { continue }
            use(board, .ioPort(0xc0d0 | ((opt & 0xf0) << 6)))
            use(board, .interrupt(mpuIRQ[opt & 3]))
        }
        return (uses, moved)
    }

    /// The PC-9801-118 as the core sets it up at reset.
    public struct Board118: Equatable, Sendable {
        /// The FM sound's base port (cs4231.port[4]).
        public var ioPort: Int
        /// The IRQ the PCM sound raises (cs4231.dmairq), nil for none.
        public var pcmInterrupt: Int?
        /// The IRQ the FM timer raises, nil for none.
        public var fmInterrupt: Int?
        /// Next to a PC-9801-86 (sound IDs 68h and 46h): the FM timer
        /// takes the PCM interrupt (opt118if is not read) and the board's
        /// ROM is not loaded (opt118ro is not read).
        public var withPC9801_86: Bool
    }

    /// The PC-9801-118's port and interrupts with the core's moves applied,
    /// nil when the configuration has no 118 (board118_reset and
    /// cs4231io_reset: next to an 86, the 118's FM sound moves up 100h from
    /// the 86's port, and its PCM interrupt to INT0, or INT5 if the 86 has
    /// INT0, whether or not the 86 raises its interrupt; the FM timer then
    /// uses the PCM interrupt).
    public static func board118(_ values: [String: String]) -> Board118? {
        func number(_ key: String) -> Int? {
            values[key].flatMap { SettingValue.number($0, for: key) }
        }
        let sound = number("SNDboard") ?? 0
        guard [0x08, 0x68, 0x45, 0x46].contains(sound) else { return nil }
        let with86 = sound == 0x68 || sound == 0x46
        var port = number("opt118io") ?? 0x188
        var pcm = number("opt118ip") ?? 12
        var fm = number("opt118if") ?? 12
        if with86 {
            let (port86, irq86) = pc9801_86(number("opt86BRD") ?? 0)
            if port == port86 { port += 0x100 }
            if pcm == irq86 { pcm = irq86 != 3 ? 3 : 12 }
            fm = pcm
        }
        return Board118(ioPort: port, pcmInterrupt: cs4231IRQ(pcm), fmInterrupt: timerIRQ(fm),
                        withPC9801_86: with86)
    }

    /// The PC-9801-86's FM port and interrupt from its switches (bit 0 the
    /// port, bits 2-3 the interrupt; board86_reset), whether or not the
    /// interrupt is on.
    static func pc9801_86(_ opt86: Int) -> (port: Int, irq: Int) {
        (opt86 & 0x01 != 0 ? 0x188 : 0x288, opnaIRQ[((opt86 & 0x04) >> 1) | ((opt86 & 0x08) >> 3)])
    }

    /// The IRQ a CS4231 board (118, Mate-X PCM) raises for a PCM interrupt
    /// setting: cs4231io_reset_ex encodes 3, 5, 10 and 12 as 1-4, and its
    /// table (cs4231irq) turns them into IRQ 3, 6, 10 and 12. So the INT1
    /// (IRQ 5) choice raises INT2 (IRQ 6), upstream's mapping; anything
    /// else is no interrupt.
    public static func cs4231IRQ(_ setting: Int) -> Int? {
        [3: 3, 5: 6, 10: 10, 12: 12][setting]
    }

    /// The IRQ the 118's FM timer raises for an interrupt setting
    /// (board118_reset passes 3, 10, 12 and 13 to opna_timer; anything else
    /// leaves the timer without an interrupt).
    static func timerIRQ(_ setting: Int) -> Int? {
        [3, 10, 12, 13].contains(setting) ? setting : nil
    }

    /// What the enabled boards share (in the order of the resources'
    /// first use) and what the core moves.
    public static func notes(_ values: [String: String]) -> [BoardResourceNote] {
        let (uses, moved) = uses(values)
        var order: [BoardResource] = []
        var users: [BoardResource: [ExpansionBoard]] = [:]
        for use in uses {
            if users[use.resource] == nil { order.append(use.resource) }
            if !users[use.resource, default: []].contains(use.board) {
                users[use.resource, default: []].append(use.board)
            }
        }
        let shared = order.compactMap { resource -> BoardResourceNote? in
            guard let boards = users[resource], boards.count > 1 else { return nil }
            return BoardResourceNote(kind: .shared, resource: resource, boards: boards)
        }
        return moved + shared
    }
}
