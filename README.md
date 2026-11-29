# NootedRedOpt

Standalone Lilu companion kext for **NootedRed** on **macOS Tahoe (`Darwin 25`)** targeting AMD Ryzen 7 7730U (`0x15E7` / `0x1638`) with 512MB UMA VRAM. Maintained as a standalone GitHub repository independent of `NootedRed`.

## Build
```bash
rm -rf build .xmake
xmake f -p macosx -a x86_64 -m release -y -c
xmake -y
```

## OpenCore Order
Load `NootedRedOpt.kext` **after** `Lilu.kext` and `NootedRed.kext` in `config.plist` (`Kernel -> Add`).
