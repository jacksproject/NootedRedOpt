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

## AMD Ryzen 7 7730U Specifics & Graphics Acceleration Patches

* **ASIC & PCI IDs:** Targets AMD Radeon Vega / GFX9 integrated graphics (`0x1002:0x15E7` / `0x1002:0x1638`) and tags `NRedOpt,AmdAsicFamily` (`Renoir/GreenSardine`).
* **Graphics Acceleration (`IOAccelerator` / Metal / QE) Smoothness:** Subscribes to `IOAccelerator` matching notifications on the AMD iGPU and injects `NRedOpt,GfxAccelTuned`, `NRedOpt,IOAccelSmoothScheduling`, `NRedOpt,QuartzExtremePreferred`, `NRedOpt,MetalLowMemPacing`, `NRedOpt,MetalCommandQueueDepth` (`2`), `NRedOpt,ShaderCacheCoalesceHint`, `NRedOpt,SurfacePurgeThresholdMB` (`384`), and `NRedOpt,VSyncFramePacing60Hz` to smooth WindowServer / Metal frame pacing under 512MB UMA.
* **PCIe SDMA / GTT & Compositor Hints:** Publishes `NRedOpt,AmdGfxAccelEnabled`, `NRedOpt,AmdSdmaQueueSmoothHint`, and `NRedOpt,AmdGttDynamicPoolHint` on `IOPCIDevice`, plus `NRedOpt,AmdCompositorVSyncHint` and `NRedOpt,AmdDisplaySurfaceCacheHint` on `IOFramebuffer`.
* **Optional Board / Subsystem Filtering:** Reads PCI Subsystem Vendor (`0x2C`) and Subsystem Device (`0x2E`) IDs so you can scope tuning to a specific OEM board (e.g., ASUS `0x1043`) via `-NRedOptSubVendor=` and `-NRedOptSubSystem=`.
* **512MB UMA & DPM Hints:** Publishes `NRedOpt,AmdUmaLocked512MB`, `NRedOpt,AmdGFX9ClockCapHint`, `NRedOpt,AmdCStateSafeHint`, `NRedOpt,VRAMBudgetMB` (`512`), and `NRedOpt,DetectedApertureMB` on the matched PCIe iGPU node.
* **NootedRed Load Telemetry:** Tracks `NootedRed` kext hook invocations (`NootedRedHookHits` and `hooks=`) whenever `nredOptProcessKext` runs.

## Inspecting Status (`sysctl` & IORegistry)

### Read-Only `sysctl` Node (`debug.nredopt`)

Query the live single-line status string directly in Terminal:

```bash
sysctl debug.nredopt
```

Example output:
```text
debug.nredopt: version=1.0.0 active=1 arch=Renoir/GreenSardine device=0x1638 subsys=0x1043:0x1582 filter_sub=0x1043:* vram_mb=512 aperture_mb=512 conns=1 accel_nodes=1 gfx_accel=1 smooth60=1 metalsafe=1 sleepfix=1 powerhints=1 hooks=1 skipped=0 applies=1 wakes=0
```

### IORegistry Service Node (`NRedOptStatus`)

Inspect the structured `NRedOptStatus` dictionary on `NRedOptService`:

```bash
ioreg -r -c NRedOptService -l
```

Reported keys inside `NRedOptStatus`:
* `Version` — Kext module version string (`1.0.0`)
* `AmdAsicFamily` — Detected AMD ASIC family string (`Renoir/GreenSardine`)
* `BoardSubsysFilter` — Active subsystem filter (`none`, `0x1043:*`, `*:0x1582`, or `0x1043:0x1582`)
* `Active` — `Yes` once a matching AMD `0x15E7` / `0x1638` framebuffer has been configured
* `GfxAccelHintsEnabled` — `Yes` unless `-NRedOptNoGfxAccel` is passed
* `TunedAcceleratorNodes` — Number of matched AMD `IOAccelerator` service nodes tuned
* `MatchedDeviceID` — Detected PCI Device ID (`0x15e7` / `5607` or `0x1638` / `5688`)
* `MatchedSubVendorID` / `MatchedSubSystemID` — Detected PCI Subsystem Vendor and Device IDs
* `VRAMBudgetMB` — Target UMA budget hint (`512`)
* `DetectedApertureMB` — Largest detected PCI BAR aperture in MB
* `ConnectionCount` — Active display connections inspected on `IOFramebuffer`
* `NootedRedHookHits` / `FilteredSkips` — Hook callback counter and skipped non-matching board counter
* `Smooth60Hz` / `MetalSafeGuard` / `SleepFixEnabled` / `PowerHintsEnabled` / `VerboseLogging` — Active boot-arg states
* `ApplyCount` / `WakeReapplyCount` — Initial apply and post-wake re-verification counters

## Boot Arguments

* `-NRedOptSmooth` — Enable 60Hz framebuffer and `IOAccelerator` VSync frame pacing, cursor overlay safe flags, internal panel 60Hz hints, and smooth backlight curve tags.
* `-NRedOptMetalSafe` — Enable `NRedOpt,AmdMetalBatchGuard` on matched AMD `IOFramebuffer` and `IOAccelerator` nodes for Metal command-buffer stability under 512MB UMA.
* `-NRedOptNoGfxAccel` — Disable `IOAccelerator` / Metal / QE / SDMA / GTT graphics acceleration smoothness hints.
* `-NRedOptSubVendor=0x1043` — Only apply tweaks if the AMD iGPU PCI Subsystem Vendor ID matches (e.g. `0x1043` for ASUS; accepts `0x`-prefixed or raw hex).
* `-NRedOptSubSystem=0x1582` — Only apply tweaks if the AMD iGPU PCI Subsystem Device ID matches (can be combined with `-NRedOptSubVendor=`).
* `-NRedOptNoSleepFix` — Disable wake-time property re-verification on `setPowerState`.
* `-NRedOptNoPowerHints` — Skip PCIe/DPM/GFX9 clock/C-state power-management and 512MB UMA power-budget hints on the AMD iGPU.
* `-NRedOptVerbose` — Enable verbose debug logging (including ASIC family, `IOAccelerator` tuning, subsystem IDs, filter skips, kext hook slide/size, BAR aperture MB, and refresh attributes).
* `-NRedOptOff` — Disable `NootedRedOpt` at startup.

## License

Copyright (c) 2026 Shahin Sharkar. Licensed under the MIT License.
