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

## Dynamic Boot Argument (`nredopt=...`)

Instead of stacking many separate flags, use `nredopt=<profile_or_hex_mask>` (plus optional `nredopt_verbose=1` or `-NRedOptVerbose` when debugging):

* **No flag / `nredopt=balanced` (Default)** — Automatically enables 60Hz smoothness, Metal batch guard, `IOAccelerator` / SDMA / GTT hints, AMD UMA/DPM hints, and wake re-verification (`0x1f`).
* **`nredopt=smooth`** — Focuses on 60Hz framebuffer/display pacing, `IOAccelerator` acceleration hints, and wake restoration (`0x15`).
* **`nredopt=metal`** — Focuses on Metal command-buffer batch guard, `IOAccelerator` acceleration hints, AMD UMA/DPM hints, and wake restoration (`0x1e`).
* **`nredopt=max`** — Enables all tuning features plus verbose logging (`0x3f`).
* **`nredopt=off`** — Disables all `NootedRedOpt` tuning (`0x00`).
* **`nredopt=0x1b` (Hex Bitmask)** — Directly sets feature bits: bit `0` (`0x01`) = Smooth60Hz, bit `1` (`0x02`) = MetalSafe, bit `2` (`0x04`) = GfxAccelHints, bit `3` (`0x08`) = PowerHints, bit `4` (`0x10`) = SleepFix, bit `5` (`0x20`) = VerboseLogs.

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
debug.nredopt: version=1.0.0 profile=balanced mask=0x1f active=1 arch=Renoir/GreenSardine device=0x1638 subsys=0x1043:0x1582 filter_sub=none vram_mb=512 aperture_mb=512 conns=1 accel_nodes=1 hooks=1 skipped=0 applies=1 wakes=0
```

### IORegistry Service Node (`NRedOptStatus`)

Inspect the structured `NRedOptStatus` dictionary on `NRedOptService`:

```bash
ioreg -r -c NRedOptService -l
```

Reported keys inside `NRedOptStatus`:
* `Version` — Kext module version string (`1.0.0`)
* `ActiveProfile` / `ActiveFeatureMask` — Resolved dynamic profile name (`balanced`, `smooth`, `metal`, `max`, `mask`, `off`) and bitmask (`0x1f`, etc.)
* `AmdAsicFamily` — Detected AMD ASIC family string (`Renoir/GreenSardine`)
* `BoardSubsysFilter` — Active subsystem filter (`none`, `0x1043:*`, `*:0x1582`, or `0x1043:0x1582`)
* `Active` — `Yes` once a matching AMD `0x15E7` / `0x1638` framebuffer has been configured
* `GfxAccelHintsEnabled` / `Smooth60Hz` / `MetalSafeGuard` / `SleepFixEnabled` / `PowerHintsEnabled` / `VerboseLogging` — Resolved feature states
* `TunedAcceleratorNodes` — Number of matched AMD `IOAccelerator` service nodes tuned
* `MatchedDeviceID` / `MatchedSubVendorID` / `MatchedSubSystemID` — Detected PCI IDs
* `VRAMBudgetMB` / `DetectedApertureMB` — Target 512MB UMA budget and largest PCI BAR aperture in MB
* `ConnectionCount` — Active display connections inspected on `IOFramebuffer`
* `NootedRedHookHits` / `FilteredSkips` — Hook callback counter and skipped non-matching board counter
* `ApplyCount` / `WakeReapplyCount` — Initial apply and post-wake re-verification counters

## Additional / Override Boot Arguments

* `nredopt=<profile|hex_mask>` — Single dynamic boot-arg for testing (`balanced`, `smooth`, `metal`, `max`, `off`, or hex mask such as `0x1f`).
* `nredopt_verbose=1` or `-NRedOptVerbose` — Enables verbose debug logging alongside any profile.
* `-NRedOptSubVendor=0x1043` — Only apply tweaks if the AMD iGPU PCI Subsystem Vendor ID matches (e.g. `0x1043` for ASUS; accepts `0x`-prefixed or raw hex).
* `-NRedOptSubSystem=0x1582` — Only apply tweaks if the AMD iGPU PCI Subsystem Device ID matches (can be combined with `-NRedOptSubVendor=`).
* `-NRedOptSmooth` / `-NRedOptMetalSafe` / `-NRedOptNoGfxAccel` / `-NRedOptNoPowerHints` / `-NRedOptNoSleepFix` / `-NRedOptOff` — Legacy or fine-grained override flags.

## License

Copyright (c) 2026 Shahin Sharkar. Licensed under the MIT License.
