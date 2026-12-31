**DKB Recomp — Performance Edition v1.0.0** is the first release of the performance-focused fork of
[Lucas-blip-png/dkb-pc-recomp](https://github.com/Lucas-blip-png/dkb-pc-recomp) (based on `v0.7.3` / `75e470d7`). It
bundles a full lifter/build/runtime optimization pass, all verified performance flags enabled by default, a
hardware-accelerated Direct2D/DirectWrite pre-launch settings menu, and a modernized dark/gold setup installer.

> **No game data is included, and no release ever will include any.** You build the game locally from your own legally
> dumped copy of *Donkey Kong Bananza* (**1.0.0** or **3.2.0** — `.nup`, `.nx`, or ExeFS + RomFS folders).

## Performance & stability highlights

Measured on a Ryzen 7 8845HS + RTX 4070 (`scene_res = full`, 3.2.0 dump):

- **1620p live gameplay (Turbo ON, unlocked):** 1% lows jumped from **`40.4–46.0 fps` → `58.0–58.8 fps`** (**+28% to +45%**), mean **`86.4–86.8 fps`**, and **`0` frames `>25 ms`** in 7,632 frames (down from `24–32 / min`).
- **1620p live gameplay (No-Turbo, 60-cap):** **`60.0 fps` mean**, **`52.6–58.0 fps` 1% low**, `1 >25 ms` (`27.1 ms`) in 82.3 s.
- **1620p live gameplay (No-Turbo, unlocked):** **`77.4–79.3 fps` mean**, **`50.0–53.3 fps` 1% low**, **`0 / 11,598`** frame-bound frames.
- **1080p Elephant live gameplay (No-Turbo):** **`60.0 fps` mean**, **`51.9 fps` 1% low**, **`0 >25 ms`** in 23.3 s.
- **`bench_mountain_v2` (No-Turbo, `v2_pfini_1`):** **`75.5 fps` (`13.25 ms`) mean**, worst frame **`44.30 ms`** (down from `64.49 ms`).
- **Async `pool_fini` deferral:** **`0.0 ms`** waited on queued calls (`80/80` queued in benchmark; `120–129` queued vs `1–6` sync in live gameplay runs).
- **Binary size:** `dkb.exe` shrank from **`221.0 MB` → `126.6 MB`** (**−42.7%**) with `-O2`, `--gc-sections --icf=safe`, and `--strip-debug` (`.pdata` preserved).

## What changed

### Lifter & build pipeline
- Added XMM2 SIMD lowering (`recomp/simd_c.py`, `runtime/simd.h`) and fast floating-point modes (`DKB_FAST_FP`, `DKB_FAST_FP_RN` in `runtime/simd_fp.h`).
- Enabled `-O2`, `-ffunction-sections -fdata-sections`, LLD `--gc-sections --icf=safe`, and `--strip-debug` by default in `tools/build_game.py` (with `--gen-o1`, `--strict-fp`, `--no-gc-icf`, `--keep-debug`, and optional `--pgo-sample PATH`).

### Kernel, memory, sync & renderer
- **Kernel & dispatch:** direct virtual-core hand-off at SVC return (`sched_handoff = 1`), spin backoff, and dispatch fast paths.
- **Vulkan memory & sync:** write-watch thaw backoff, fine-grained `gen_lock`, deferred guest texture reads (`nx2_read_nowait = 1`), ahead-of-read write-back copies (`wb_ahead = 1`), and async `pool_fini` cleanup.
- **Replay & draw path:** async replay (`replay_async = 1`), batched ring publishing (`rec_batch = 16`), `par_slice_min = 96`, `cs_barrier = game`, `usnap_opt = 1`, compact `PmKey` / `MemoKey`, redundant bind skips, `cfg_version` caching, and deduplicated `prepare_draw_pipe_miss()`.

### Pre-launch settings menu (Windows)
- New hardware-accelerated **Direct2D + DirectWrite** pre-launch launcher (`runtime/launcher_win.cpp`), dynamically loading `d2d1.dll` and `dwrite.dll` with zero extra DLLs.
- Warm obsidian/gold/emerald Win11 aesthetic with dark titlebar, rounded corners, real 256×256 banana icon from `dkb.exe`, and VSync-paced animations.
- 5 tabs (**Display**, **Graphics**, **Performance**, **Controls & Audio**, **Game**), live DLSS/FSR/XeSS DLL detection, `Reset defaults`, and `Don't show launcher on startup` (hold `Shift` or pass `--launcher` to reopen).
- Terminal console and startup splash screen are hidden by default (`console = 0`, `splash = 0`).

### Modernized installer & updater
- Updated `installer/gui.py` to match the obsidian/gold theme with a header banana icon and Win11 dark titlebar/rounded corners.
- Updated `installer/update.py` to check `INFINITY99K/dkb-pc-recomp` releases.
- Removed incompatible RecompLauncher packaging (`tools/release/recomplauncher.json` and duplicate `DKB-Recomp.exe`).

## Download

| Package | Platform | Notes |
| --- | --- | --- |
| `DKB-Launcher.exe` | Windows 10/11 x64 | Recommended. Downloads the tools zip, verifies SHA-256, builds from your dump, and checks for future updates. |
| `DKB-Setup-1.0.0-windows.zip` | Windows 10/11 x64 | Full offline-ready tools bundle with the modernized GUI setup. |
| `dkb-release.txt` | Launcher manifest | Version, asset sizes, and SHA-256 checksums. |
| `DKB-Setup-1.0.0-linux-x86_64.tar.gz` | Linux x86-64 | Preview source package (`setup.sh`). |
| `DKB-Setup-1.0.0-x86_64.AppImage` / `aarch64.AppImage` | Linux | Preview self-contained AppImages. |
| `DKB-Setup-1.0.0-macos-arm64.zip` | macOS 14.4+ arm64 | Preview source package (`setup.command`). |

## Credits

Built on upstream **[Lucas-blip-png/dkb-pc-recomp](https://github.com/Lucas-blip-png/dkb-pc-recomp)** (`v0.7.3`) and
**[TotK Recomp](https://github.com/valentderah/totk-pc-recomp)** by valentderah, plus Eglantine (Eden Emulator Project),
Ryujinx, GRAnimated/DKBananza, libvpx, Switchbrew, and all contributors listed in `THIRD_PARTY_NOTICES.md`.

Licensed under **GPL-3.0-or-later** (`LICENSE`); files originating from TotK Recomp keep their **MIT** terms
(`LICENSE-MIT`).

**Source diff vs upstream `75e470d7`:** https://github.com/INFINITY99K/dkb-pc-recomp/tree/perf-edition
