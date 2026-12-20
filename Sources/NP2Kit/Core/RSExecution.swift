// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

import NP2CoreAPI

/// Host execution is independent of the guest CPUID and clock.
public enum RSBackend: String, CaseIterable, Sendable {
    case automatic, portable, tso, hvf

    var cValue: np2a_rs_backend {
        switch self {
        case .automatic: NP2A_RS_AUTOMATIC
        case .portable: NP2A_RS_PORTABLE
        case .tso: NP2A_RS_VM_TSO
        case .hvf: NP2A_RS_VM_ARM
        }
    }
}

/// A snapshot. Counters span backend changes, never machine changes.
public struct RSStatus: Equatable, Sendable {
    public let requested: RSBackend
    public let jit, vm, tso: Bool
    /// The saved configuration, the running hardware and the CPUs started by the guest.
    public let requestedProcessors, processors, onlineMask: Int
    public var onlineProcessors: Int { onlineMask.nonzeroBitCount }
    public let starts, slices, ipis: UInt64
    public let decoded, scalar, assists, boundary, compiled: UInt64
    public let runs, iterations, memoryRuns, rejected, virtualRuns, virtualErrors, virtualMemoryRuns: UInt64

    init(_ s: np2a_rs_status) {
        requested = RSBackend.allCases.first { $0.cValue == s.requested } ?? .automatic
        (jit, vm, tso) = (s.jit, s.vm, s.tso)
        requestedProcessors = Int(s.requested_cpus)
        processors = Int(s.processors)
        onlineMask = Int(s.online_mask)
        (starts, slices, ipis) = (s.starts, s.slices, s.ipis)
        (decoded, scalar, assists, boundary, compiled) = (s.decoded, s.scalar, s.assists, s.boundary, s.compiled)
        (runs, iterations, memoryRuns, rejected) = (s.runs, s.iterations, s.memory_runs, s.rejected)
        (virtualRuns, virtualErrors) = (s.virtual_runs, s.virtual_errors)
        virtualMemoryRuns = s.virtual_memory_runs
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
