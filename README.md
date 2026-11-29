# NootedRedOpt

Standalone Lilu companion kext for **NootedRed** on **macOS Tahoe (`Darwin 25`)**, tailored for AMD Ryzen 7 7730U (`0x15E7` / `0x1638`, Renoir / Green Sardine GFX9) with a write-protected BIOS 512MB UMA VRAM budget.

## Build from Source

1. Clone **Lilu** and **MacKernelSDK** into the repository root (or parent/build directory):
   ```bash
   git clone --depth=1 https://github.com/acidanthera/Lilu.git
   git clone --depth=1 https://github.com/acidanthera/MacKernelSDK.git
   ```
2. Configure and build with `xmake`:
   ```bash
   rm -rf build .xmake
   xmake f -p macosx -a x86_64 -m release -y -c
   xmake -y
   ```
3. Locate the packaged kext under `build/macosx/x86_64/release/NootedRedOpt.kext`.

## OpenCore Installation

1. Copy `NootedRedOpt.kext` into `EFI/OC/Kexts/`.
2. Add `NootedRedOpt.kext` to `config.plist` under `Kernel -> Add` **after** `Lilu.kext` and `NootedRed.kext`.
3. Set `MinKernel` to `25.0.0` (macOS Tahoe) if scoping to Darwin 25.

## AMD Ryzen 7 7730U Specifics

* **ASIC & PCI IDs:** Targets AMD Radeon Vega / GFX9 integrated graphics (`0x1002:0x15E7` / `0x1002:0x1638`) and tags `NRedOpt,AmdAsicFamily` (`Renoir/GreenSardine`).
* **512MB UMA Budget:** Publishes `NRedOpt,AmdUmaLocked512MB` and `NRedOpt,VRAMBudgetMB` (`512`) alongside `NRedOpt,DetectedApertureMB` so you can track write-protected BIOS UMA allocations without changing BIOS settings.
* **DPM & Video Decode Hints:** Publishes `NRedOpt,AmdDpmHint` on the PCIe iGPU node and `NRedOpt,AmdVcnDecSafeHint` on `IOFramebuffer` to aid stability under constrained 512MB UMA on macOS Tahoe.

## Inspecting Status (`sysctl` & IORegistry)

### Read-Only `sysctl` Node (`debug.nredopt`)

Query the live single-line status string directly in Terminal:

```bash
sysctl debug.nredopt
```

Example output:
```text
debug.nredopt: version=1.0.0 active=1 arch=Renoir/GreenSardine device=0x1638 vram_mb=512 aperture_mb=512 conns=1 smooth60=1 sleepfix=1 powerhints=1 applies=1 wakes=0
```

### IORegistry Service Node (`NRedOptStatus`)

Inspect the structured `NRedOptStatus` dictionary on `NRedOptService`:

```bash
ioreg -r -c NRedOptService -l
```

Reported keys inside `NRedOptStatus`:
* `Version` — Kext module version string (`1.0.0`)
* `AmdAsicFamily` — Detected AMD ASIC family string (`Renoir/GreenSardine`)
* `Active` — `Yes` once an AMD `0x15E7` / `0x1638` framebuffer has been matched and configured
* `MatchedDeviceID` — Detected PCI Device ID (`0x15e7` / `5607` or `0x1638` / `5688`)
* `VRAMBudgetMB` — Target UMA budget hint (`512`)
* `DetectedApertureMB` — Largest detected PCI BAR aperture in MB
* `ConnectionCount` — Active display connections inspected on `IOFramebuffer`
* `Smooth60Hz` / `SleepFixEnabled` / `PowerHintsEnabled` / `VerboseLogging` — Active boot-arg states
* `ApplyCount` / `WakeReapplyCount` — Initial apply and post-wake re-verification counters

## Boot Arguments

* `-NRedOptSmooth` — Enable 60Hz framebuffer attribute inspection across connections, internal panel 60Hz hints, and smooth backlight curve tags.
* `-NRedOptNoSleepFix` — Disable wake-time property re-verification on `setPowerState`.
* `-NRedOptNoPowerHints` — Skip PCIe/DPM power-management and 512MB UMA power-budget hints on the AMD iGPU.
* `-NRedOptVerbose` — Enable verbose debug logging (including ASIC family, BAR aperture MB, connection index, and refresh attributes).
* `-NRedOptOff` — Disable `NootedRedOpt` at startup.

## License

Copyright (c) 2026 Shahin Sharkar. Licensed under the MIT License.
