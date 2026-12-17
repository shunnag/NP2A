# Guest-reachable exit(1): cbus/ideio.c panic(), ia32_panic()

**Seen at:** 5939e0c (rev.22-271).

## What happens

- cbus/ideio.c: an IDE command the emulation does not know ends in `panic("ideio: unknown command %.2x", dat)`, which shows a message box and calls `exit(1)` (ideio.c:380-391, called at :1265). A guest program can send any command byte, so a guest can end the emulator, without np2.cfg being saved or disk caches flushed.
- i386c/ia32/interface.c: ia32_panic() ends in `exit(1)` unless IA32_REBOOT_ON_PANIC is defined (interface.c:270-283). The CMake builds define it (NP2kai_ia32_definitions), so this one only concerns other build files.
- cbus/scsicmd.c: SCSICMD_ERR calls exit(1), but only with `_WIN32 && TRACE`.

## Suggestion

A real drive answers an unknown command with an aborted-command error. In ideio.c the default case could do what the commented-out lines nearby do:

```c
  default:
    TRACEOUT(("ideio: unknown command %.2x", dat));
    cmdabort(drv);
    break;
```

and panic() could go (cmdabort() sets DRDY|ERR, the ABRT error bit and raises the interrupt).

(NP2A does not carry a patch for this: it maps exit() in the C sources to a function that resets the machine after the frame, which also covers any exit() added later.)
