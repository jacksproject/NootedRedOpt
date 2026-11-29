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

## Live `sysctl` Switching (`debug.nredopt`)

`debug.nredopt` is readable and writable (`CTLFLAG_RW`) so you can switch tokens or profiles live without rebooting. Removing a token with `-token` or writing `"off"` automatically removes that token's `NRedOpt,*` properties from `IOPCIDevice`, `IOFramebuffer`, and `IOAccelerator` in IORegistry:

```bash
# Replace active mask with smooth + gfx + boot
sudo sysctl -w debug.nredopt="smooth,gfx,boot"

# Add thermal management live to the current mask
sudo sysctl -w debug.nredopt="+thermal"

# Remove thermal token live (also strips thermal properties from iGPU, FB, and IOAccelerator)
sudo sysctl -w debug.nredopt="-thermal"

# Disable all tuning live (clears all NRedOpt,* properties)
sudo sysctl -w debug.nredopt="off"
```

## Opt-In Dynamic Boot Argument (`nredopt=...`)

By default, **all patches remain disabled (`mask=0x00`, `enabled=0`)** until you explicitly enable one or more tokens in `boot-args` or write to `debug.nredopt`. Combine any comma-separated tokens in a single `nredopt=` argument:

* **No `nredopt=` flag (Default)** — Everything stays disabled (`profile=disabled`, `mask=0x00`, `enabled=0`). `NRedOptService` still loads so you can inspect `sysctl debug.nredopt` and `NRedOptStatus`.
* **`nredopt=boot`** — Enables **only** fast-boot optimizations (`0x80`).
* **`nredopt=gfx`** — Enables **only** extended graphics acceleration patches (`0x04`).
* **`nredopt=smooth,gfx,boot`** — Enables 60Hz smoothness + extended graphics acceleration + fast boot (`0x85`).
* **`nredopt=balanced`** — Enables `smooth,gfx,sleep,thermal,boot` (`0xd5`).
* **`nredopt=max`** — Enables all tuning features (`smooth,metal,gfx,power,sleep,thermal,boot` -> `0xdf`).
* **`nredopt=max,verbose`** — Enables all tuning features plus verbose kernel logging (`0xff`).
* **`nredopt=0x87` (Hex Bitmask)** — Combine bits directly: `0x01` = `smooth`, `0x02` = `metal`, `0x04` = `gfx`, `0x08` = `power`, `0x10` = `sleep`, `0x20` = `verbose`, `0x40` = `thermal`, `0x80` = `boot`.

### Supported Tokens for `nredopt=` and `debug.nredopt`

| Token | Bit Mask | Effect & Cleanup Scope |
| :--- | :--- | :--- |
| `smooth` (`60hz`) | `0x01` | 60Hz framebuffer refresh inspection, cursor overlay safe flag, internal panel 60Hz, smooth backlight curve (`IOFramebuffer` & `IOAccelerator` VSync key) |
| `metal` (`metalsafe`) | `0x02` | Metal command-buffer batch guard and VCN decode safe hint (`IOFramebuffer` & `IOAccelerator` batch guard key) |
| `gfx` (`accel`) | `0x04` | Extended `IOAccelerator` / Metal / WindowServer acceleration (`IOSurfaceTextureRecycle`, `MetalAsyncComputeQueues=2`, `CoreAnimationLayerBatchHint`, `AmdGfx9WavefrontPacking`, `AmdZeroCopyDisplayBlit`, `AmdRingBufferPreallocKB=2048`, `QueueDepth=2`, `PurgeThreshold=384MB`), framebuffer triple-buffer/linear-blit/layer-cap hints, and PCIe prefetch/BAR coalesce/SDMA/GTT hints (`IOPCIDevice`, `IOFramebuffer`, `IOAccelerator`) |
| `power` (`dpm`, `uma`) | `0x08` | AMD PCIe power management, DPM, GFX9 clock cap, C-state safe, and 512MB UMA hints (`IOPCIDevice`) |
| `sleep` (`wake`) | `0x10` | Re-apply active properties on system wake (`setPowerState`) |
| `verbose` (`debug`) | `0x20` | Verbose `DBGLOG` diagnostics |
| `thermal` (`cool`, `heat`) | `0x40` | AMD SMU thermal envelope (`Tctl` target `82°C`, throttle `92°C`, STAPM `15W`), idle GFX clock gating, PSR display idle power save, and `IOAccelerator` thermal pace clamp (`IOPCIDevice`, `IOFramebuffer`, `IOAccelerator`) |
| `boot` (`fast`, `fastboot`) | `0x80` | Single-pass fast boot initialization, cached `IOPCIDevice`/`IOFramebuffer`/`IOAccelerator` registry handles (O(1) re-apply without repeated registry scans), early PSP handshake & deferred probe skip hints (`IOPCIDevice`, `IOFramebuffer`, `IOAccelerator`) |
| `balanced` | `0xd5` | Shorthand for `smooth,gfx,sleep,thermal,boot` |
| `max` (`all`) | `0xdf` | Shorthand for `smooth,metal,gfx,power,sleep,thermal,boot` |
| `off` (`none`, `0`) | `0x00` | Force all features disabled and strip all `NRedOpt,*` registry properties |

## Inspecting Status (`sysctl` & IORegistry)

### Read/Write `sysctl` Node (`debug.nredopt`)

Query the live single-line status string directly in Terminal (includes `fastboot=` and `apply_us=` boot apply timing):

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
* `-NRedOptSmooth` / `-NRedOptMetalSafe` / `-NRedOptGfxAccel` / `-NRedOptPowerHints` / `-NRedOptSleepFix` / `-NRedOptThermal` / `-NRedOptFastBoot` / `-NRedOptVerbose` — Standalone opt-in equivalents if you prefer individual flags.

## GitHub Actions CI & Automated Releases

Every push and pull request runs `.github/workflows/build.yml` on `macos-latest` using `xmake` (`-p macosx -a x86_64 -m release`) and uploads `NootedRedOpt-release.zip` (plus its `.sha256` checksum) as a workflow artifact.

Pushing a version tag (e.g., `git tag v1.0.0 && git push origin v1.0.0`) or running **Build and Release NootedRedOpt.kext** via `workflow_dispatch` with a `release_tag` automatically generates commit changelogs since the previous tag, creates a GitHub Release, and attaches `NootedRedOpt-release.zip` and `NootedRedOpt-release.zip.sha256`.

## License

Copyright (c) 2026 Shahin Sharkar. Licensed under the MIT License.