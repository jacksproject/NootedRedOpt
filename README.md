# NootedRedOpt

Standalone Lilu companion kext for **NootedRed** on **macOS Tahoe (`Darwin 25`)**, designed for AMD Ryzen 7 7730U (`0x15E7` / `0x1638`) with 512MB UMA VRAM.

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

* `-NRedOptSmooth` — Enable 60Hz framebuffer attribute inspection and set `NRedOpt,60HzSmooth` to true.
* `-NRedOptVerbose` — Enable verbose debug logging.
* `-NRedOptOff` — Disable `NootedRedOpt` at startup.
