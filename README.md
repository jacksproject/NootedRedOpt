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

## Opt-In Dynamic Boot Argument (`nredopt=...`)

By default, **all patches remain disabled (`mask=0x00`, `enabled=0`)** until you explicitly enable one or more tokens in `boot-args`. Combine any comma-separated tokens in a single `nredopt=` argument:

* **No `nredopt=` flag (Default)** — Everything stays disabled (`profile=disabled`, `mask=0x00`, `enabled=0`). `NRedOptService` still loads so you can inspect `sysctl debug.nredopt` and `NRedOptStatus`.
* **`nredopt=smooth`** — Enables **only** 60Hz framebuffer/display smoothness (`0x01`).
* **`nredopt=smooth,metal`** — Enables 60Hz smoothness + Metal/VCN batch guard (`0x03`).
* **`nredopt=smooth,metal,gfx`** — Enables 60Hz smoothness + Metal guard + `IOAccelerator` / SDMA / GTT hints (`0x07`).
* **`nredopt=max`** — Enables all tuning features (`smooth`, `metal`, `gfx`, `power`, `sleep` -> `0x1f`).
* **`nredopt=max,verbose`** — Enables all tuning features plus verbose kernel logging (`0x3f`).
* **`nredopt=0x07` (Hex Bitmask)** — Combine bits directly: `0x01` = `smooth`, `0x02` = `metal`, `0x04` = `gfx`, `0x08` = `power`, `0x10` = `sleep`, `0x20` = `verbose`.

### Supported Tokens for `nredopt=`

| Token | Bit Mask | Effect |
| :--- | :--- | :--- |
| `smooth` (`60hz`) | `0x01` | 60Hz framebuffer refresh inspection, cursor overlay safe flag, internal panel 60Hz, smooth backlight curve |
| `metal` (`metalsafe`) | `0x02` | Metal command-buffer batch guard and VCN decode safe hint |
| `gfx` (`accel`) | `0x04` | `IOAccelerator` scheduling/Metal pacing (`QueueDepth=2`, `PurgeThreshold=384MB`) + SDMA/GTT/compositor hints |
| `power` (`dpm`, `uma`) | `0x08` | AMD PCIe power management, DPM, GFX9 clock cap, C-state safe, and 512MB UMA hints |
| `sleep` (`wake`) | `0x10` | Re-apply active properties on system wake (`setPowerState`) |
| `verbose` (`debug`) | `0x20` | Verbose `DBGLOG` diagnostics |
| `balanced` | `0x01 \| 0x04 \| 0x10` (`0x15`) | Shorthand for `smooth,gfx,sleep` |
| `max` (`all`) | `0x1f` | Shorthand for `smooth,metal,gfx,power,sleep` |
| `off` (`none`, `0`) | `0x00` | Force all features disabled |

## Inspecting Status (`sysctl` & IORegistry)

### Read-Only `sysctl` Node (`debug.nredopt`)

Query the live single-line status string directly in Terminal:

```bash
sysctl debug.nredopt
```

Example output with no `nredopt=` boot-arg:
```text
debug.nredopt: version=1.0.0 profile=disabled mask=0x00 enabled=0 active=0 arch=Renoir/GreenSardine device=0x0000 subsys=0x0000:0x0000 filter_sub=none vram_mb=512 aperture_mb=0 conns=0 accel_nodes=0 hooks=0 skipped=0 applies=0 wakes=0
```

Example output with `nredopt=smooth,metal`:
```text
debug.nredopt: version=1.0.0 profile=smooth,metal mask=0x03 enabled=1 active=1 arch=Renoir/GreenSardine device=0x1638 subsys=0x1043:0x1582 filter_sub=none vram_mb=512 aperture_mb=512 conns=1 accel_nodes=0 hooks=1 skipped=0 applies=1 wakes=0
```

### IORegistry Service Node (`NRedOptStatus`)

Inspect the structured `NRedOptStatus` dictionary on `NRedOptService`:

```bash
ioreg -r -c NRedOptService -l
```

## Optional Board Filter & Legacy Flags

* `-NRedOptSubVendor=0x1043` — Only apply enabled tokens if the AMD iGPU PCI Subsystem Vendor ID matches (e.g. `0x1043` for ASUS).
* `-NRedOptSubSystem=0x1582` — Only apply enabled tokens if the AMD iGPU PCI Subsystem Device ID matches.
* `-NRedOptSmooth` / `-NRedOptMetalSafe` / `-NRedOptGfxAccel` / `-NRedOptPowerHints` / `-NRedOptSleepFix` / `-NRedOptVerbose` — Standalone opt-in equivalents if you prefer individual flags.

## License

Copyright (c) 2026 Shahin Sharkar. Licensed under the MIT License.
