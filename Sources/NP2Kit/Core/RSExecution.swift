// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

import NP2CoreAPI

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
