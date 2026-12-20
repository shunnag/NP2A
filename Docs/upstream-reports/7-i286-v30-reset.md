# The i286 C core loses the selected V30 on reset

Observed on the PC-9801 build of NP2kai 5939e0c. This concerns the C
interpreters in `i286c`. The IA-32 build uses a different CPU.

## Reproduction

1. Boot a 2HD disk containing the following loop with SW3-8 clear.
2. Select V30 with SW3-8 and reset. Check the result in RAM again.
3. Save a state, switch back to 80286 and reset. Load the V30 state
   in a fresh instance initially configured as 80286.

```asm
    cli
    mov ax, 2600h
    mov ds, ax
again:
    mov ax, sp
    push sp
    pop bx
    sub ax, bx
    mov [0], ax
    mov byte [2], 98h
    inc word [4]
    jmp again
```

The boot marker at 26002h confirms that the disk ran. NP2kai's 80286
handler saves the original SP and the V30 handler saves SP after the
decrement. The word at 26000h should therefore be 0 and 2 respectively.
Before the fix both runs produced 0 even though the BIOS indicated V30
with SW3-8 set. The loop counter at 26004h also checks that execution
resumes after loading.

The [PUSH SP test in PC-9801 Bible](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=21)
describes this distinction. For a visual test, use the
[diagnostic disk](../en/performance.md#identify-the-active-cpu-on-screen).
It displays the same delta, then halts. Its result word at 26000h encodes
the CPU family and four memory checks together.

## Cause and proposed fix

`pccore_set` selects `CPU_TYPE` before `CPU_RESET()`.
`i286c_reset` clears `i286core.s`, which contains that selection. The
later dispatch in `pccore.c` consequently enters the 80286 interpreter.
Also, `i286c_initialize` builds the V30 tables only if the initial
configuration requested V30. A DIP change or state load can select it
later in the same instance.

[Patch 0011](../../Patches/NP2kai/0011-i286-preserve-v30-on-reset.patch)
preserves the type across the clear and initialises the separate V30
tables unconditionally. The saved CPU structure is unchanged. The
[regression test](../../Tests/NP2KitTests/FloppyBootTests.swift) runs with
`swift test --filter v30InstructionDispatchAfterReset`.
