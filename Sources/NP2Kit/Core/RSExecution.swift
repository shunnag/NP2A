// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

import NP2CoreAPI
import Foundation

/// Host execution is independent of the guest CPUID and clock.
public enum RSBackend: String, CaseIterable, Sendable {
    case automatic, portable, tso, hvf, turbo

    var cValue: np2a_rs_backend {
        switch self {
        case .automatic: NP2A_RS_AUTOMATIC
        case .portable: NP2A_RS_PORTABLE
        case .tso: NP2A_RS_VM_TSO
        case .hvf: NP2A_RS_VM_ARM
        case .turbo: NP2A_RS_TURBO
        }
    }
}

/// A snapshot. Counters span backend changes, never machine changes.
public struct RSStatus: Equatable, Sendable {
    public let requested: RSBackend
    public let textTransfer: RSTextTransfer?
    public let jit, vm, tso: Bool
    public let hasAPIC: Bool
    /// The saved configuration, the running hardware and the CPUs started by the guest.
    public let requestedProcessors, processors, onlineMask: Int
    public var onlineProcessors: Int { onlineMask.nonzeroBitCount }
    public let starts, slices, ipis: UInt64
    /// Host dispatch attempts may outnumber committed batches after retries.
    public let batches, parallel, jobs, conflicts, userBatches, userParallel: UInt64
    /// Sampled overlap of host jobs with diagnostics enabled, zero if unmeasured.
    public let peak: Int
    /// Next frame's target on eligible code. Zero means inactive.
    public let boost: Int
    public let boostSaved, boostLimited: UInt64
    public let decoded, scalar, assists, boundary, compiled: UInt64
    public let runs, iterations, memoryRuns, rejected, virtualRuns, virtualErrors, virtualMemoryRuns: UInt64

    init(_ s: np2a_rs_status) {
        textTransfer = RSTextTransfer(s)
        requested = RSBackend.allCases.first { $0.cValue == s.requested } ?? .automatic
        (jit, vm, tso) = (s.jit, s.vm, s.tso)
        hasAPIC = s.apic_present
        requestedProcessors = Int(s.requested_cpus)
        processors = Int(s.processors)
        onlineMask = Int(s.online_mask)
        (starts, slices, ipis) = (s.starts, s.slices, s.ipis)
        (batches, parallel, jobs, conflicts) = (s.batches, s.parallel, s.jobs, s.conflicts)
        (userBatches, userParallel, peak) = (s.user_batches, s.user_parallel, Int(s.peak))
        (decoded, scalar, assists, boundary, compiled) = (s.decoded, s.scalar, s.assists, s.boundary, s.compiled)
        (runs, iterations, memoryRuns, rejected) = (s.runs, s.iterations, s.memory_runs, s.rejected)
        (virtualRuns, virtualErrors) = (s.virtual_runs, s.virtual_errors)
        virtualMemoryRuns = s.virtual_memory_runs
        (boost, boostSaved, boostLimited) = (Int(s.boost), s.boost_saved, s.boost_limited)
    }
}

/// A snapshot of a user-enabled NPCLIP session. No clipboard content is
/// read by polling the emulator. A reset or a new driver invalidates it.
public struct RSTextTransfer: Equatable, Sendable {
    let session: UInt32
    let limit: UInt32
    let generation: UInt32
    let bytes: UInt32
    public let pending: Bool
    public var ready: Bool { limit > 0 }
    public var hasText: Bool { generation != 0 && bytes > 0 }

    init?(_ s: np2a_rs_status) {
        guard s.text_session != 0 else { return nil }
        session = s.text_session
        limit = s.text_limit
        pending = s.text_pending != 0
        generation = s.text_received
        bytes = s.text_bytes
    }

    static func encode(_ text: String, limit: UInt32) -> Data? {
        let capacity = Int(limit / 2)
        guard !text.isEmpty, text.utf8.prefix(capacity * 3 + 1).count <= capacity * 3,
              !text.utf8.contains(0) else { return nil }
        let windows = text.replacingOccurrences(of: "\r\n", with: "\n")
            .replacingOccurrences(of: "\r", with: "\n")
            .replacingOccurrences(of: "\n", with: "\r\n")
        guard windows.utf16.count <= capacity else { return nil }
        return windows.data(using: .utf16LittleEndian)
    }

    static func decode(_ data: Data) -> String? {
        guard !data.isEmpty, data.count.isMultiple(of: 2),
              let text = String(data: data, encoding: .utf16LittleEndian),
              !text.utf8.contains(0) else { return nil }
        return text.replacingOccurrences(of: "\r\n", with: "\n")
    }
}

/// Windows must release its file objects before the emulator can save.
public struct RSSharedFolderBusy: Error, Sendable {}

extension EmulatorSession {
    /// Called after the Mac app has opened the selected bookmark. A path
    /// in an imported INI file by itself is never an authorisation.
    public func setReadOnlyNTFolder(_ folder: String?) async throws -> Bool {
        try await perform { core in
            guard let folder else { return core.api.pointee.rs_share_folder(nil) }
            return folder.withCString { core.api.pointee.rs_share_folder($0) }
        }
    }

    /// Convert only on an explicit transfer. All port operations share
    /// the core's serial frame boundary, including a concurrent reset.
    public func sendText(_ text: String, to endpoint: RSTextTransfer) async throws -> Bool {
        guard !endpoint.pending, let data = RSTextTransfer.encode(text, limit: endpoint.limit) else { return false }
        return try await perform { core in
            data.withUnsafeBytes { buffer in
                core.api.pointee.rs_text_send(endpoint.session, buffer.bindMemory(to: UInt8.self).baseAddress!,
                                              UInt32(data.count))
            }
        }
    }

    public func receiveText(from endpoint: RSTextTransfer) async throws -> String? {
        guard endpoint.hasText, endpoint.bytes <= endpoint.limit else { return nil }
        let data: Data? = try await perform { core in
            var data = Data(count: Int(endpoint.bytes))
            let received = data.withUnsafeMutableBytes { buffer in
                core.api.pointee.rs_text_receive(endpoint.session, endpoint.generation,
                                                 buffer.bindMemory(to: UInt8.self).baseAddress!, endpoint.bytes)
            }
            return received ? data : nil
        }
        return data.flatMap(RSTextTransfer.decode)
    }
}

extension EmulatorCore {
    /// nil for a core built without RS, including PC-9801.
    public var rsStatus: RSStatus? {
        var status = np2a_rs_status()
        guard api.pointee.rs_get_status(&status) == NP2A_OK else { return nil }
        return RSStatus(status)
    }

    /// Change execution between frames. No hardware reset is needed.
    @discardableResult
    public func selectRSBackend(_ mode: RSBackend) throws -> RSStatus {
        try EmulatorError.check(api.pointee.rs_select(mode.cValue))
        guard let status = rsStatus else { throw EmulatorError.failed }
        return status
    }
}
