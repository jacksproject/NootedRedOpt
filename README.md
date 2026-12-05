# NootedRedOpt

A small Lilu companion kext that runs next to [NootedRed](https://github.com/ChefKissInc/NootedRed) on macOS Tahoe
(Darwin 25) for an AMD Ryzen 7 7730U laptop (PCI device IDs `0x15E7` Barcelo / `0x1638` Cezanne, Vega / GFX9 iGPU).

## What it actually does

NootedRedOpt is a **status and labelling tool**. When it is enabled it:

1. Finds the AMD iGPU on the PCI bus and records its device ID, subsystem IDs and BAR aperture size.
2. Parses the `nredopt=` boot argument and the live `debug.nredopt` sysctl into a feature mask.
3. Writes `NRedOpt,*` properties onto the `IOPCIDevice`, `IOFramebuffer` and `IOAccelerator` nodes in the IORegistry, **only if** `-NRedOptApplyRegistryProps` is also in `boot-args`. Without that argument nothing is written.
4. Exposes a status string (`sysctl debug.nredopt`) and an `NRedOptStatus` dictionary on `NRedOptService`.
5. Counts when the NootedRed kext loads, only if `-NRedOptEnableKextHook` is set (it does not patch or route anything in it).
6. Joins the power-management tree as a small two-state power driver (`NRedOptService`) whose only job is to count sleep and wake events.

## What it does not do

**It does not change performance, battery life, temperatures, boot time or rendering.**

The `NRedOpt,*` properties are labels that this kext invents. Neither macOS, NootedRed nor Apple's AMD drivers read
them, so setting them has no effect on the hardware. The code makes no register writes, no SMU or PCI configuration
writes, and does not hook or patch NootedRed or any Apple driver.

Feature names such as `thermal`, `boot`, `gfx` or `amoled` only decide which labels are written. For example, the
thermal values (82 °C target, 92 °C throttle, 15 W) are stored as properties, but nothing enforces them.

Real graphics acceleration on this GPU comes from NootedRed itself. Settings that do affect smoothness and power
live in macOS and your EFI, not in this kext (see *What actually helps* below).

## Why keep it

It can be useful as a diagnostic: the IORegistry shows the detected GPU ID, aperture size and which feature mask was
applied. If you only want a working system, you can leave the kext out of your EFI.

## Build

1. Clone Lilu and MacKernelSDK into the repository root:
   ```bash
   git clone --depth=1 https://github.com/acidanthera/Lilu.git
   git clone --depth=1 https://github.com/acidanthera/MacKernelSDK.git
   ```
2. Build with xmake:
   ```bash
   rm -rf build .xmake
   xmake f -p macosx -a x86_64 -m release -y -c
   xmake -y
   ```
3. The kext is in `build/macosx/x86_64/release/NootedRedOpt.kext`.

## Install (OpenCore)

1. Copy `NootedRedOpt.kext` to `EFI/OC/Kexts/`.
2. Add it to `config.plist` under `Kernel -> Add`, **after** `Lilu.kext` and `NootedRed.kext`.
3. Optionally set `MinKernel` to `25.0.0` to load it only on Tahoe.

With no `nredopt=` argument the kext loads but stays idle (`mask=0x000`). Setting `nredopt=` alone changes the status string only; add `-NRedOptApplyRegistryProps` to actually write the labels.

## Usage

Enable features with a comma-separated list in `boot-args`, or change them at runtime:

```bash
sudo sysctl -w debug.nredopt="smooth,gfx"
sudo sysctl -w debug.nredopt="off"      # remove all NRedOpt,* properties (needs -NRedOptApplyRegistryProps)
```

| Token | Mask | Labels written |
| :--- | :--- | :--- |
| `smooth` (`60hz`) | `0x001` | 60 Hz / cursor / backlight-curve labels on `IOFramebuffer` |
| `metal` (`metalsafe`) | `0x002` | Metal batch-guard labels |
| `gfx` (`accel`) | `0x004` | Acceleration, surface and queue labels |
| `power` (`dpm`, `uma`) | `0x008` | Power-management and UMA labels on `IOPCIDevice` |
| `sleep` (`wake`) | `0x010` | Re-writes the labels after system wake |
| `verbose` (`debug`) | `0x020` | Extra kernel log output |
| `thermal` | `0x040` | Thermal target labels |
| `boot` (`fast`) | `0x080` | Boot labels; stops after the first matching device |
| `amoled` (`oled`, `vivid`) | `0x100` | Colour and contrast labels |
| `battery` (`eco`) | `0x200` | Battery labels |
| `gfxhacks` (`hacks`) | `0x400` | Compositor labels |
| `balanced` | `0x2d5` | `smooth,gfx,sleep,thermal,boot,battery` |
| `max` (`all`) | `0x7df` | All feature tokens |
| `off` (`none`, `0`) | `0x000` | Remove all labels |

A raw hex mask can be given as `nredopt_mask=0x105` in `boot-args` (or as a token in the sysctl).

Other arguments: `-NRedOptOff` (do not start), `-NRedOptVerbose`, `nredopt_subvendor=0x1043` and
`nredopt_subsys=0x....` (apply only on a matching board). Arguments that carry a value must not start with a dash,
because the kernel treats dash-prefixed arguments as plain on/off flags. The tunables `nredopt_queue`,
`nredopt_tilemb` and `nredopt_sdmakb` only change the numbers shown in the status output.

## Inspect

```bash
sysctl debug.nredopt                 # one-line status
ioreg -r -c NRedOptService -l        # status dictionary
ioreg -l | grep NRedOpt              # all labels
```

## What actually helps

- **System Settings → Accessibility → Display:** Reduce transparency and Reduce motion.
- A static wallpaper, and the default display resolution.
- Battery and sleep settings that suit a Hackintosh:
  ```bash
  sudo pmset -a hibernatemode 0 autopoweroff 0 standby 0
  ```
- Keeping NootedRed up to date, and watching for Tahoe support notes from its maintainers.
- A larger iGPU memory carve-out in the BIOS where the firmware allows it.

## Status

Experimental. This kext has not been shown to improve anything. If it ever causes boot problems, remove it from
`config.plist` or boot with `-NRedOptOff`.

## License

Copyright (c) 2026 Shahin Sharkar. Licensed under the MIT License.
