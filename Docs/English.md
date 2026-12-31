# NP2A-RS

[日本語](../README.md) · [Common controls](en/guide.md) · [Research notes (Japanese)](RS/README.md)

**An experimental PC-9821 for Apple silicon, with one, two, four or eight processors.** RS implements an x86 execution engine and an Arm64 JIT. It shares the [NP2kai](https://github.com/AZO234/NP2kai) machine, peripherals, architectural state and selected instruction services. The PC-9801 keeps its V30 and 80286 cores.

This branch builds on [NP2A 0.86.104.260905.21](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.21). The experimental app keeps its own preferences and save states. [Build 20 verification (Japanese)](RS/build20.md)

## Windows on the PC-9821

A new PC-9821 starts with two RS CPUs, Automatic (Arm64 JIT), 64 MB of extended memory, Xe10 graphics, PC-9801-86 sound and a primary IDE hard disk and CD-ROM. PCI is off. Existing settings are preserved.

To preview these defaults, open **Settings → Machine → Review 2-CPU Setup… → Restore Defaults**. This keeps the current PCI setting and existing drives. Choose **Apply**, then reset only after shutting down Windows. Windows needs the PC-9800 MPS multiprocessor HAL to use both CPUs. Enable seamless input after installing the NT mouse driver.

To boot a powered-off copy of a PC-9800 MPS installation without changing your regular settings, give the absolute path to an HDI (ANEX86) or an NHD (T98-Next). Windows writes directly to this file.

```sh
app="/Applications/NP2A-RS.app"
disk="$HOME/Windows 2000.hdi"
open -n -a "$app" "$disk" --args --windows-2000 "$disk" --fast-start
"$app/Contents/MacOS/NP2A-RS" --help
```

This selects two CPUs, no PCI, Xe10 and PC-9801-86. Match the original installation with `--pci`, `--display xe10|npdisp|off` and `--audio 86|wss|sb16|off`. Use `--no-seamless` without the NT mouse driver. When invoking the binary directly, select the same file if macOS asks. Add `--check` to test the image header, size, permissions and advisory lock without booting. It never prompts and may return 77 until access is granted. Do not use the same disk in another session.

NP2A-RS starts with its built-in BIOS and 16-dot font. Choose [external ROM images](en/disks.md#roms-and-saved-files) in Settings → General. Use the built-in system BIOS for multiple CPUs. **No ROMs, operating systems or disk images are included.**
Have a copy of your own bootable disk image ready.

If other tasks on the Mac interrupt audio, try `--audio-buffer-ms 80`. The default is 50 ms. A target of 80 or 100 ms gives playback more time to absorb brief stalls and adds latency. The option applies to this launch only.

Use **Machine → Speed → Fast forward until a key or click** for a silent boot. The first guest key or click returns to normal speed. To see both CPU graphs, open **Machine → Send Key → CTRL+SHIFT+ESC** and select **Performance** in Task Manager.

In **Settings → Machine**, preview the two-CPU Windows 2000 configuration. Start with a copy of the guest disk and keep the PCI configuration used at installation. The [desktop guide](RS/windows2000-desktop.md) covers optional [NP21/W drivers](https://simk98.github.io/np21w/download.html), the seamless mouse, accelerated graphics, sound, data disks, text transfer and a read-only Mac folder. See the [measurements and limitations](RS/windows2000-performance.md). Both guides are in Japanese.

Microsoft Windows 2000 Professional for the PC-9800 series ran on **two CPUs**, the [limit for this edition](RS/windows2000.md#エディションとcpu数). Both CPUs passed the floating-point tests on the original release, SP4, and SP4 with Update Rollup 1 v2 (KB891861). The graphs show a test pinned to each processor on the original release.

| Task Manager | Device Manager |
| :---: | :---: |
| [![Both processors under load](images/rs-win2000-cpus.png)](images/rs-win2000-cpus.png) | [![NEC PC-9800 MPS Multiprocessor device working correctly](images/rs-win2000-mps.png)](images/rs-win2000-mps.png) |

<details>
<summary>Compare one and two CPUs after SP4 and Update Rollup 1 v2 (KB891861)</summary>

The Mac app booted a fresh copy of the same disk for each run. Both configurations kept APIC enabled for the installed multiprocessor HAL. The graphs show CPU usage inside Windows.

| One CPU | Two CPUs |
| :---: | :---: |
| [<img src="images/rs-win2000-app-1.png" width="420" alt="One CPU history graph in Task Manager">](images/rs-win2000-app-1.png) | [<img src="images/rs-win2000-app.png" width="420" alt="Two CPU history graphs in Task Manager">](images/rs-win2000-app.png) |

[Per-CPU results](images/rs-win2000-context.png) · [Installed updates](images/rs-win2000-updates.png) · [Original release on one CPU with APIC enabled](images/rs-win2000-1-apic.png)

</details>

<sub>Microsoft Windows 2000 Professional · Used with permission from Microsoft.</sub>

[Setup and HAL selection](RS/windows2000.md) · [SP4 and KB891861 v2](RS/windows2000.md#更新後の2-cpuとカーネル) · [Windows timings](RS/windows2000.md#windowsでの測定結果) · [x87 performance](RS/x87.md) (Japanese)

With Python 3, generate either offline report from the repository root. Both use the recorded results and work without Windows media. Choose a new file for each report.

- `Scripts/check-rs-win2000-samples --html Windows2000.html` compares guest workloads, video transfers and Mac CPU time.
- `Scripts/report-rs-fpu RS-FPU.html` shows the floating-point tests with screenshots and timings.

[CPU Lab for x87](RS/README.md#cpu-labでx87を試す) runs the same arithmetic as the Windows probe directly from a boot disk. See the results for [four](images/rs-lab-x87-4.png) and [eight](images/rs-lab-x87-8.png) guest processors.

## Try it on a Mac

Use macOS 27.3 or later on Apple silicon, Xcode 27.3 and Python 3.9 or later. Skip the first two commands if you are already at the root of an `NP2A-RS` checkout.

```sh
git clone --branch NP2A-RS https://github.com/shunnag/NP2A.git NP2A-RS
cd NP2A-RS
git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
Scripts/build-mac --test
Scripts/test-rs-lab --build-only --write-disk out/CPU-Lab.hdm
open out/NP2A-RS.app
```

1. In **Settings → Machine**, choose **PC-9821**, **RS-CPU (IA-32)**, **2 CPUs** and **Automatic (Arm64 JIT)**. Use the built-in BIOS with a PC-9801VX or VM compatibility model.
2. Drop `CPU-Lab.hdm` on FDD1 and reset with **⌥⌘R**. Check the per-CPU results and the shared ticket count. Use a fresh filename to rebuild the disk.
3. Try four or eight processors. **Started CPUs** counts the CPUs your guest has brought online. A single-threaded DOS guest normally starts just one.

| Four CPUs running Linux/98 | Eight CPUs running CPU Lab |
| :---: | :---: |
| [<img src="images/rs-linux98-4.png" width="420" alt="Linux/98 running user code on four processors">](images/rs-linux98-4.png) | [<img src="images/rs-lab.png" width="420" alt="Eight CPUs passing the CPU Lab test">](images/rs-lab.png) |

The execution backend can be changed while running. TSO is an optional experiment for translated loops inside an Arm VM. Keep Automatic for everyday use. The clock shown is a guest timing target. Reduce it if audio breaks up.

RS has a separate app ID and library. It does not auto-update. Use copies of your own disks. A saved machine includes its processor configuration. Keep experimental saves separate from your [mainline NP2A](https://github.com/shunnag/NP2A/tree/main) saves.

[Guest systems](RS/smp.md) · [Measurements](RS/results.md) · [Tests](RS/tests.md) · [Porting](RS/port.md) · [MIT licence](../LICENSE) · [Third-party notices](../THIRD-PARTY-NOTICES.md)
