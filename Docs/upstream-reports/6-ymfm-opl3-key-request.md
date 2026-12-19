# A held OPL3 note can restart on loading the same state into a new machine

Observed with NP2kai 5939e0c on both the IA-32 and i286 builds, on the
PC-9801-118 and Sound Blaster 16 with `USE_MAME_BSD`. The relevant code
arrived in 455e254 (NP21/W rev.98).

## Reproduction

1. Sustain a tone on channel 1 of the YMF262, then save its state.
2. Let it play for a second. Load the state into that machine and capture
   the next second of PCM.
3. Initialise a fresh machine with the same settings. Load the same state
   before generating audio, then capture the same number of samples.

NP2A runs this comparison in `StateSaveSoundTests.loadIntoNewCoreMatchesLoadIntoSameCore`.
To exercise freshly allocated operator storage on macOS, use the following command.

    swift test --sanitize address --filter loadIntoNewCoreMatchesLoadIntoSameCore

At 44,100 Hz, the first sample in the 118 test on IA-32 was 3894 in
the existing machine and 4177 in the new machine. The allocator exposed a
waveform difference. The comparison itself detected it.

## Cause

`fm_operator::keyonoff` in `sound/mamebsd/ymfm_fm.ipp` sets
`m_keyon_request` on a rising edge. A second edge between two operator
clocks is meant to trigger a new attack even if the key is still down
when `clock_keystate` next runs. The constructor, `reset` and
`save_restore` all omit this byte. Until the first clock, its value
can come from a previous note or from the allocator. Restoring a held
note sets both the key state and the live key bits, so that extra byte
can restart the attack.

The effect also occurs with the chip alone. Generate 2,897 samples with
the test's OPL3 register sequence, save the chip, then compare the next
50,000 samples after restoring into each chip. To reproduce without
depending on allocator contents, write a key-on to the destination chip
before loading and do not advance its clock. The destination had 29
differences even after a reset. Clearing the latch on reset and load
gave identical output in all three cases (fresh chip, pending key-on,
pending key-on followed by reset). The chip state remained 1,002 bytes.

## Fix

Initialise `m_keyon_request` to zero in the operator constructor and reset.
Clear it on restore, leaving the current request alone on save. This keeps
the existing operator state layout. The transient request has no field
in that layout.

NP2A's patch 0010 specialises reset and save/restore for
`opl3_registers` in the compiled `ymfm_opl.cpp`. The chip wrapper
resets the operators before use. On an upstream update, compare these
two specialisations with the generic methods in `ymfm_fm.ipp`, and
retire the patch once the generic implementation handles this latch.
