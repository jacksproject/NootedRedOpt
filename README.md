# NootedRedOpt

Standalone Lilu companion kext for **NootedRed** on **macOS Tahoe (`Darwin 25`)**, designed for AMD Renoir / Green Sardine (`0x15E7` / `0x1638`) with 512MB UMA VRAM.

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

## Boot Arguments

* `-NRedOptSmooth` — Enable 60Hz framebuffer attribute inspection across connections, internal panel 60Hz hints, and smooth backlight curve tags.
* `-NRedOptNoSleepFix` — Disable wake-time property re-verification on `setPowerState`.
* `-NRedOptNoPowerHints` — Skip PCIe power-management and power-budget property hints on the AMD iGPU.
* `-NRedOptVerbose` — Enable verbose debug logging (including BAR aperture MB, connection index, and refresh attributes).
* `-NRedOptOff` — Disable `NootedRedOpt` at startup.

## License

Copyright (c) 2026 Shahin Sharkar. Licensed under the MIT License.
