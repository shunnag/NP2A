# NP2A-RS

[日本語](../README.md) · [Common controls](en/guide.md) · [Research notes (Japanese)](RS/README.md)

**An experimental PC-9821 for Apple silicon, with one, two, four or eight processors.** RS implements an x86 execution engine and an Arm64 JIT. It shares the [NP2kai](https://github.com/AZO234/NP2kai) machine, peripherals, architectural state and selected instruction services. The PC-9801 keeps its V30 and 80286 cores.

## Try it on a Mac

From a local `NP2A-RS` checkout, use macOS 27.3 or later on Apple silicon, Xcode 27.3 and Python 3.9 or later.

```sh
git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
Scripts/build-mac --test
Scripts/test-rs-lab --build-only --write-disk out/CPU-Lab.hdm
open out/NP2A-RS.app
```

1. In **Settings → Machine**, choose **PC-9821**, **RS (IA-32)**, **2 CPUs** and **Automatic (Arm64 JIT)**. Use the built-in BIOS with a PC-9801VX or VM compatibility model.
2. Drop `CPU-Lab.hdm` on FDD1 and reset with **⌥⌘R**. Check the per-CPU results and the shared ticket count. Use a fresh filename to rebuild the disk.
3. Try four or eight processors. **Started CPUs** counts the CPUs your guest has brought online. A single-threaded DOS guest normally starts just one.

<img src="images/rs-lab.png" width="640" alt="Eight CPUs passing the CPU Lab test">

The execution backend can be changed while running. TSO is an optional experiment for translated loops inside an Arm VM. Keep Automatic for everyday use. The clock shown is a guest timing target. Reduce it if audio breaks up.

RS has a separate app ID and library. It does not auto-update. Use copies of your own disks. A saved machine includes its processor configuration. Keep experimental saves separate from your [mainline NP2A](https://github.com/shunnag/NP2A/tree/main) saves.

[Guest systems](RS/smp.md) · [Measurements](RS/results.md) · [Tests](RS/tests.md) · [Porting](RS/port.md) · [MIT licence](../LICENSE) · [Third-party notices](../THIRD-PARTY-NOTICES.md)
