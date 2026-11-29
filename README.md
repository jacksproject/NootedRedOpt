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

## IPS-to-AMOLED Tone & Vivid Color Hints (`amoled`)

Because a physical IPS LCD panel on a Ryzen 7 7730U laptop has lower native contrast and softer color saturation than an AMOLED display, the `amoled` token (`0x100`, alias `oled` / `vivid`, or `-NRedOptAmoled`) publishes vivid saturation/contrast/gamma hints onto `IOFramebuffer` and `IOAccelerator` (and can be paired with a custom `.icc` display profile in **System Settings -> Displays** for full color-table calibration):

* **Framebuffer (`IOFramebuffer`):** `NRedOpt,IpsAmoledToneEnabled`, `NRedOpt,AmoledVividColorBoost`, `NRedOpt,AmoledDeepBlackContrast`, `NRedOpt,AmoledGammaCurveTenths` (`23` / ~2.3 curve), `NRedOpt,AmoledSaturationPct` (`118%`), `NRedOpt,AmoledContrastPct` (`108%`), `NRedOpt,IpsPanelTypeHint` (`"IPS-to-AMOLED-Tone"`), and `NRedOpt,AmoledColorSpaceHint` (`"DisplayP3-Vivid-OLED"`).
* **Accelerator (`IOAccelerator`):** `NRedOpt,IpsAmoledLutHint`, `NRedOpt,AmoledSaturationPct` (`118%`), and `NRedOpt,AmoledContrastPct` (`108%`).
* **Live toggle & cleanup:** Enable with `sudo sysctl -w debug.nredopt="+amoled"` or remove with `sudo sysctl -w debug.nredopt="-amoled"` to strip all `amoled` keys cleanly.

## Live `sysctl` Switching (`debug.nredopt`)

`debug.nredopt` is readable and writable (`CTLFLAG_RW`) so you can switch tokens or profiles live without rebooting. Removing a token with `-token` or writing `"off"` automatically removes that token's `NRedOpt,*` properties from `IOPCIDevice`, `IOFramebuffer`, and `IOAccelerator` in IORegistry:

```bash
# Enable IPS-to-AMOLED tone hints live
sudo sysctl -w debug.nredopt="+amoled"

# Remove AMOLED tone hints live
sudo sysctl -w debug.nredopt="-amoled"

# Replace active mask with smooth + gfx + boot + amoled
sudo sysctl -w debug.nredopt="smooth,gfx,boot,amoled"

# Disable all tuning live (clears all NRedOpt,* properties)
sudo sysctl -w debug.nredopt="off"
```

## Opt-In Dynamic Boot Argument (`nredopt=...`)

By default, **all patches remain disabled (`mask=0x000`, `enabled=0`)** until you explicitly enable one or more tokens in `boot-args` or write to `debug.nredopt`. Combine any comma-separated tokens in a single `nredopt=` argument:

* **No `nredopt=` flag (Default)** — Everything stays disabled (`profile=disabled`, `mask=0x000`, `enabled=0`). `NRedOptService` still loads so you can inspect `sysctl debug.nredopt` and `NRedOptStatus`.
* **`nredopt=amoled`** — Enables **only** IPS-to-AMOLED vivid color/contrast/gamma hints (`0x100`).
* **`nredopt=smooth,amoled`** — Enables 60Hz smoothness + IPS-to-AMOLED tone hints (`0x101`).
* **`nredopt=balanced`** — Enables `smooth,gfx,sleep,thermal,boot` (`0x0d5`).
* **`nredopt=max`** — Enables all tuning features (`smooth,metal,gfx,power,sleep,thermal,boot,amoled` -> `0x1df`).
* **`nredopt=max,verbose`** — Enables all tuning features plus verbose kernel logging (`0x1ff`).
* **`nredopt=0x105` (Hex Bitmask)** — Combine bits directly: `0x001` = `smooth`, `0x002` = `metal`, `0x004` = `gfx`, `0x008` = `power`, `0x010` = `sleep`, `0x020` = `verbose`, `0x040` = `thermal`, `0x080` = `boot`, `0x100` = `amoled`.

### Supported Tokens for `nredopt=` and `debug.nredopt`

| Token | Bit Mask | Effect & Cleanup Scope |
| :--- | :--- | :--- |
| `smooth` (`60hz`) | `0x001` | 60Hz framebuffer refresh inspection, cursor overlay safe flag, internal panel 60Hz, smooth backlight curve (`IOFramebuffer` & `IOAccelerator` VSync key) |
| `metal` (`metalsafe`) | `0x002` | Metal command-buffer batch guard and VCN decode safe hint (`IOFramebuffer` & `IOAccelerator` batch guard key) |
| `gfx` (`accel`) | `0x004` | Extended `IOAccelerator` / Metal / WindowServer acceleration (`IOSurfaceTextureRecycle`, `MetalAsyncComputeQueues=2`, `CoreAnimationLayerBatchHint`, `AmdGfx9WavefrontPacking`, `AmdZeroCopyDisplayBlit`, `AmdRingBufferPreallocKB=2048`, `QueueDepth=2`, `PurgeThreshold=384MB`), framebuffer triple-buffer/linear-blit/layer-cap hints, and PCIe prefetch/BAR coalesce/SDMA/GTT hints (`IOPCIDevice`, `IOFramebuffer`, `IOAccelerator`) |
| `power` (`dpm`, `uma`) | `0x008` | AMD PCIe power management, DPM, GFX9 clock cap, C-state safe, and 512MB UMA hints (`IOPCIDevice`) |
| `sleep` (`wake`) | `0x010` | Re-apply active properties on system wake (`setPowerState`) |
| `verbose` (`debug`) | `0x020` | Verbose `DBGLOG` diagnostics |
| `thermal` (`cool`, `heat`) | `0x040` | AMD SMU thermal envelope (`Tctl` target `82°C`, throttle `92°C`, STAPM `15W`), idle GFX clock gating, PSR display idle power save, and `IOAccelerator` thermal pace clamp (`IOPCIDevice`, `IOFramebuffer`, `IOAccelerator`) |
| `boot` (`fast`, `fastboot`) | `0x080` | Single-pass fast boot initialization, cached `IOPCIDevice`/`IOFramebuffer`/`IOAccelerator` registry handles (O(1) re-apply without repeated registry scans), early PSP handshake & deferred probe skip hints (`IOPCIDevice`, `IOFramebuffer`, `IOAccelerator`) |
| `amoled` (`oled`, `vivid`) | `0x100` | IPS-to-AMOLED vivid saturation (`118%`), contrast (`108%`), gamma curve (`2.3`), deep-black contrast hints, and DisplayP3-Vivid-OLED panel hints (`IOFramebuffer` & `IOAccelerator`) |
| `balanced` | `0x0d5` | Shorthand for `smooth,gfx,sleep,thermal,boot` |
| `max` (`all`) | `0x1df` | Shorthand for `smooth,metal,gfx,power,sleep,thermal,boot,amoled` |
| `off` (`none`, `0`) | `0x000` | Force all features disabled and strip all `NRedOpt,*` registry properties |

## Inspecting Status (`sysctl` & IORegistry)

### Read/Write `sysctl` Node (`debug.nredopt`)

Query the live single-line status string directly in Terminal (includes `amoled=`):

```bash
sysctl debug.nredopt
```

### IORegistry Service Node (`NRedOptStatus`)

Inspect the structured `NRedOptStatus` dictionary on `NRedOptService`:

```bash
ioreg -r -c NRedOptService -l
```

## Optional Board Filter & Legacy Flags

* `-NRedOptSubVendor=0x1043` — Only apply enabled tokens if the AMD iGPU PCI Subsystem Vendor ID matches (e.g. `0x1043` for ASUS).
* `-NRedOptSubSystem=0x1582` — Only apply enabled tokens if the AMD iGPU PCI Subsystem Device ID matches.
* `-NRedOptSmooth` / `-NRedOptMetalSafe` / `-NRedOptGfxAccel` / `-NRedOptPowerHints` / `-NRedOptSleepFix` / `-NRedOptThermal` / `-NRedOptFastBoot` / `-NRedOptAmoled` / `-NRedOptVerbose` — Standalone opt-in equivalents if you prefer individual flags.

## License

Copyright (c) 2026 Shahin Sharkar. Licensed under the MIT License.
