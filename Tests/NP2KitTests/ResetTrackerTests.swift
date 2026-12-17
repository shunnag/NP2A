//
// ResetTrackerTests.swift: a pending reset follows the values.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Foundation
import Testing
@testable import NP2Kit

struct ResetTrackerTests {
    private let defaults = MachineSettings(kind: .pc9821).values

    /// 44.1 -> 48 -> 44.1 kHz: pending, then not.
    @Test func undoingAChangeClearsIt() {
        var tracker = ResetTracker()
        #expect(tracker.pending(settings: defaults, images: [:]).isEmpty, "nothing before the start")
        tracker.machineWasReset(settings: defaults, images: [:])
        var settings = defaults
        settings["SampleHz"] = "48000"
        #expect(tracker.pending(settings: settings, images: [:]) == ["SampleHz"])
        settings["SampleHz"] = defaults["SampleHz"]
        #expect(tracker.pending(settings: settings, images: [:]).isEmpty)
    }

    /// Settings that apply at once never make a reset pending.
    @Test func liveSettingsDoNotCount() {
        var tracker = ResetTracker()
        tracker.machineWasReset(settings: defaults, images: [:])
        var settings = defaults
        settings["volume_F"] = "1"
        settings["skipline"] = settings["skipline"] == "true" ? "false" : "true"
        #expect(tracker.pending(settings: settings, images: [:]).isEmpty)
    }

    /// Restore Defaults back to the values the machine runs with clears it;
    /// a reset with the new values clears it too.
    @Test func restoreAndReset() {
        var tracker = ResetTracker()
        var running = defaults
        running["pc_model"] = "VM"
        tracker.machineWasReset(settings: running, images: [:])
        var settings = running
        settings["pc_model"] = "VX"
        settings["ExMemory"] = "3"
        #expect(tracker.pending(settings: settings, images: [:]) == ["ExMemory", "pc_model"])
        settings["pc_model"] = "VM"
        settings["ExMemory"] = running["ExMemory"]
        #expect(tracker.pending(settings: settings, images: [:]).isEmpty)
        settings["ExMemory"] = "3"
        tracker.machineWasReset(settings: settings, images: [:])
        #expect(tracker.pending(settings: settings, images: [:]).isEmpty)
    }

    /// Hard disk images: attaching makes a reset pending, removing it again
    /// clears that.
    @Test func images() {
        var tracker = ResetTracker()
        tracker.machineWasReset(settings: defaults, images: ["ide0": "/a.hdi"])
        #expect(tracker.pending(settings: defaults, images: ["ide0": "/a.hdi"]).isEmpty)
        #expect(tracker.pending(settings: defaults, images: ["ide0": "/a.hdi", "scsi1": "/b.nhd"]) == ["scsi1"])
        #expect(tracker.pending(settings: defaults, images: [:]) == ["ide0"])
        #expect(tracker.pending(settings: defaults, images: ["ide0": ""]) == ["ide0"])
    }

    /// An image the machine could not open: it runs without it, so neither
    /// removing it nor leaving it waits for a reset; another image does, and
    /// so does the same image once NP2A sets it again (chosen again, with
    /// access). A reset starts afresh.
    @Test func unopenedImage() throws {
        var tracker = ResetTracker()
        tracker.machineWasReset(settings: defaults, images: ["ide0": "/gone.hdi", "scsi0": "/b.nhd"])
        tracker.imageNotOpened(slot: "scsi0", path: "/other.nhd")
        #expect(tracker.unopenedImages == nil, "not the image of the reset")
        tracker.imageNotOpened(slot: "ide0", path: "/gone.hdi")
        tracker.imageNotOpened(slot: "ide0", path: "/gone.hdi")
        #expect(tracker.unopenedImages == ["ide0": "/gone.hdi"])
        #expect(tracker.pending(settings: defaults, images: ["ide0": "/gone.hdi", "scsi0": "/b.nhd"]).isEmpty)
        #expect(tracker.pending(settings: defaults, images: ["scsi0": "/b.nhd"]).isEmpty, "removed")
        #expect(tracker.pending(settings: defaults, images: ["ide0": "", "scsi0": "/b.nhd"]).isEmpty)
        #expect(tracker.pending(settings: defaults, images: ["ide0": "/new.hdi", "scsi0": "/b.nhd"]) == ["ide0"])
        #expect(tracker.pending(settings: defaults, images: ["ide0": "/gone.hdi"]) == ["scsi0"])
        // Removed by NP2A: still nothing pending.
        var removed = tracker
        removed.imageChanged(slot: "ide0")
        #expect(removed.unopenedImages == nil)
        #expect(removed.pending(settings: defaults, images: ["scsi0": "/b.nhd"]).isEmpty)
        // Chosen again: the machine would open it at a reset.
        #expect(removed.pending(settings: defaults, images: ["ide0": "/gone.hdi", "scsi0": "/b.nhd"]) == ["ide0"])
        tracker.machineWasReset(settings: defaults, images: [:])
        #expect(tracker.unopenedImages == nil)
        // Before the first reset there is nothing to mark.
        var fresh = ResetTracker()
        fresh.imageNotOpened(slot: "ide0", path: "/gone.hdi")
        #expect(fresh.unopenedImages == nil)
    }

    /// A tracker from a resume file written before NP2A kept the images it
    /// could not open still loads.
    @Test func decodesEarlierRecords() throws {
        let earlier = #"{"baseline":{"SampleHz":"44100"},"baselineImages":{"ide0":"/a.hdi"},"guestEdits":{},"isStarted":true}"#
        let tracker = try JSONDecoder().decode(ResetTracker.self, from: Data(earlier.utf8))
        #expect(tracker.isStarted)
        #expect(tracker.baselineImages == ["ide0": "/a.hdi"])
        #expect(tracker.unopenedImages == nil)
        var marked = tracker
        marked.imageNotOpened(slot: "ide0", path: "/a.hdi")
        let again = try JSONDecoder().decode(ResetTracker.self, from: JSONEncoder().encode(marked))
        #expect(again == marked)
    }

    /// The guest's own changes of the memory switches and the calendar
    /// offset are not pending; NP2A's writes are, until undone.
    @Test func guestOwnedKeys() throws {
        #expect(CoreCatalog.sharedInfo("MEMswtch")?.guestOwned == true)
        var tracker = ResetTracker()
        tracker.machineWasReset(settings: defaults, images: [:])
        var settings = defaults
        settings["MEMswtch"] = "00 00 00 00 00 00 00 00"
        settings["CAL_VOFS"] = "12345"
        #expect(tracker.pending(settings: settings, images: [:]).isEmpty, "the guest's changes")
        let before = settings
        settings["CAL_VOFS"] = "0"
        tracker.wrote(["CAL_VOFS"], before: before)
        #expect(tracker.pending(settings: settings, images: [:]) == ["CAL_VOFS"])
        settings["CAL_VOFS"] = "12345"
        #expect(tracker.pending(settings: settings, images: [:]).isEmpty, "NP2A wrote the guest's value back")
        tracker.machineWasReset(settings: settings, images: [:])
        #expect(tracker.guestEdits.isEmpty)
    }
}
