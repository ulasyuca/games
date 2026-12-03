# Earn to Die 2 — PS Vita loader

Runs the **Android version of Earn to Die 2** (v1.5.6) natively on a PS Vita by loading the
game's own ARMv7 library (`libEarnToDie2.so`) and providing a tiny Android-like environment
around it (based on [soloader-boilerplate](https://github.com/v-atamanenko/soloader-boilerplate),
so_util, FalsoJNI, vitaGL and OpenSL ES for Vita).

**This repository contains no game code or assets.** You must supply your own copy of the game.

> ⚠️ Work in progress — early test builds. Ads, in-app purchases, Google Play Games and the
> intro/outro videos are disabled.

## Requirements (one-time, on the Vita)

1. **kubridge**: copy `kubridge.skprx` to `ur0:tai/` and add it under `*KERNEL` in `ur0:tai/config.txt`:
   ```
   *KERNEL
   ur0:tai/kubridge.skprx
   ```
   Reboot afterwards.
2. **libshacccg.suprx** in `ur0:data/` (shader compiler). Get it with the *ShaRKBR33D* homebrew
   app (it extracts it for you).

## Installing the game files

From the APKMirror bundle `com.notdoppler.earntodie2 ... .apkm` (version 1.5.6):

1. Rename the `.apkm` to `.zip` and extract it. You get `base.apk` and `split_config.armeabi_v7a.apk`.
2. Rename both `.apk` files to `.zip` and extract them too.
3. On the Vita, create the folder `ux0:data/earntodie2/` and copy:
   - `lib/armeabi-v7a/libEarnToDie2.so` (from `split_config.armeabi_v7a`) → `ux0:data/earntodie2/libEarnToDie2.so`
   - the whole `assets` folder (from `base`) → `ux0:data/earntodie2/assets/`
4. Install `EarnToDie2.vpk` with VitaShell.

Final layout:
```
ux0:data/earntodie2/
├── libEarnToDie2.so
└── assets/
    ├── images/  music/  sounds/  fonts/  xml/  libraries/  locales/ ...
    └── config.txt
```

## Controls

| Vita | Action |
|---|---|
| R or ✕ | Accelerate |
| □ or △ | Boost |
| Left stick / D-pad ← / L | Tilt back |
| Left stick / D-pad → | Tilt forward |
| ○ or START | Back / pause |
| Front touch screen | Works like the phone's touch screen (menus, garage, HUD) |

The buttons press the on-screen HUD buttons. If one misses, edit
`ux0:data/earntodie2/controls.txt` (positions in 960×544 pixels) and restart.

## Files the loader writes

* `ux0:data/earntodie2/prefs.txt` — your save / settings
* `ux0:data/earntodie2/files/` — the game's own save files
* `ux0:data/earntodie2/log.txt` — log of the last run (please send this when reporting problems)

## Building

Built automatically by GitHub Actions (`.github/workflows/earntodie2-vita.yml`) with
[VitaSDK-softfp](https://github.com/vitasdk-softfp). Locally:
```
git clone --depth 1 https://github.com/Rinnegatamante/vitaGL lib/vitagl
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
```

## Credits

TheFloW (so-loader), Rinnegatamante (so_util, vitaGL, OpenSL ES port), v-atamanenko
(soloader-boilerplate, FalsoJNI), and the PS Vita homebrew community. Earn to Die 2 © Not Doppler / Toffee Games.
