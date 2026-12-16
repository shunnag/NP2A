//
// ResetTrackerTests.swift: a pending reset follows the values.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import Testing
@testable import NP2Kit

struct ResetTrackerTests {
    private let defaults = MachineSettings.defaults.values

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

    /// The guest's own changes of the memory switches and the calendar
    /// offset are not pending; NP2A's writes are, until undone.
    @Test func guestOwnedKeys() throws {
        #expect(EmulatorCore.settingInfo("MEMswtch")?.guestOwned == true)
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
