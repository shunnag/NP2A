//
// CoreTestLock.swift: mutual exclusion for tests that use the core.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Synchronization
import Testing
@testable import NP2Kit

/// A FIFO lock for async code: one holder at a time, waiters in order.
actor AsyncLock {
    private var held = false
    private var waiters: [CheckedContinuation<Void, Never>] = []

    /// Takes the lock; returns true when it had to wait for another holder.
    func lock() async -> Bool {
        guard held else {
            held = true
            return false
        }
        await withCheckedContinuation { waiters.append($0) }
        return true
    }

    /// Hands the lock to the next waiter or frees it.
    func unlock() {
        if waiters.isEmpty {
            held = false
        } else {
            waiters.removeFirst().resume()
        }
    }
}

/// Gives every test that uses the process-wide core (EmulatorCore,
/// EmulatorSession, anything that starts the NP2kai singleton) exclusive
/// use of it for the whole test, across all suites of the test process.
///
/// Swift Testing runs tests in parallel by default. The core tests live in
/// the .serialized BootTests suite and suites nested in it, which already
/// runs them one at a time; this trait does not depend on that: it is a
/// lock that a core test holds for its whole run, so a core test declared
/// anywhere is excluded from all others as long as it (or an enclosing
/// suite) carries .usesCore. BootTests applies it to all of its tests.
struct UsesCoreTrait: SuiteTrait, TestTrait, TestScoping {
    static let lock = AsyncLock()
    /// Tests inside the lock: more than one means the lock is broken.
    static let inside = Mutex(0)

    var isRecursive: Bool { true }

    func provideScope(for test: Test, testCase: Test.Case?,
                      performing function: @Sendable () async throws -> Void) async throws {
        if await Self.lock.lock() {
            // Not an error: shows that another core test was running.
            print("UsesCoreTrait: \(test.name) waited for another core test")
        }
        let overlap = Self.inside.withLock { count in
            count += 1
            return count > 1
        }
        #expect(!overlap, "two core tests are running at once")
        do {
            try await function()
        } catch {
            Self.inside.withLock { $0 -= 1 }
            await Self.lock.unlock()
            throw error
        }
        Self.inside.withLock { $0 -= 1 }
        await Self.lock.unlock()
    }
}

extension Trait where Self == UsesCoreTrait {
    /// The test uses the process-wide core: run it alone (see UsesCoreTrait).
    static var usesCore: Self { Self() }
}
