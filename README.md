# DKB Recomp — Performance Edition

[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-blue)](LICENSE)
[![Content guard](https://github.com/INFINITY99K/dkb-pc-recomp/actions/workflows/content-guard.yml/badge.svg?branch=perf-edition)](https://github.com/INFINITY99K/dkb-pc-recomp/actions/workflows/content-guard.yml)
[![Release](https://img.shields.io/github/v/release/INFINITY99K/dkb-pc-recomp?style=flat)](https://github.com/INFINITY99K/dkb-pc-recomp/releases/latest)
[![Issues](https://img.shields.io/github/issues/INFINITY99K/dkb-pc-recomp?style=flat)](https://github.com/INFINITY99K/dkb-pc-recomp/issues)

**DKB Recomp — Performance Edition** is a performance-focused fork of
[Lucas-blip-png/dkb-pc-recomp](https://github.com/Lucas-blip-png/dkb-pc-recomp) (based on `v0.7.3` / `75e470d7`):
a static recompilation of *Donkey Kong Bananza* (Nintendo Switch 2, 2025) into a native Windows x86-64 application
with a Vulkan renderer. There is no emulator at run time: the game's ARM64 code is translated to C ahead of time and
compiled into one executable, and its graphics calls are answered by a host implementation of NVN 2.

Built on [TotK Recomp](https://github.com/valentderah/totk-pc-recomp), which does the same for *Tears of the Kingdom*
on the original Switch.

> [!IMPORTANT]
> **No game files are included, and none ever will be.** You need your own copy of *Donkey Kong Bananza*, dumped
> from your own console. Instructions for obtaining those files will not be provided. The game itself is never
> downloadable: the [latest release](https://github.com/INFINITY99K/dkb-pc-recomp/releases/latest) carries the
> installer, and everyone builds the game from their own dump.

## What makes Performance Edition different

This fork ships a ground-up optimization pass across the lifter, build pipeline, Horizon kernel, Vulkan memory/sync,
and replay/draw paths — plus a native pre-launch settings menu and a modernized setup installer — all **enabled by
default** on every build produced by `DKB-Setup.exe` / `DKB-Launcher.exe`.

### Verified performance & stability (v1.0.0)

Measured on a Ryzen 7 8845HS + RTX 4070 (`scene_res = full`, base 3.2.0 dump):

| Metric | Upstream Base (`v0.7.3`) | Performance Edition (`v1.0.0`) | Change |
| --- | --- | --- | --- |
| Live 1620p, Turbo ON (unlocked) — 1% low | `40.4–46.0 fps` | **`58.0–58.8 fps`** (`86.4–86.8 fps` mean) | **+28% to +45% 1% lows** |
| Live 1620p, Turbo ON — frames `>25 ms` | `24–32 / min` | **`0` in 7,632 frames** | **Eliminated** |
| Live 1620p, No-Turbo (60-cap) | — | **`60.0 fps` mean, `52.6–58.0 fps` 1% low**, `1 >25 ms` (`27.1 ms`) in 82.3 s | Locked 60 gameplay |
| Live 1620p, No-Turbo (unlocked) | — | **`77.4–79.3 fps` mean, `50.0–53.3 fps` 1% low**, `0 / 11,598` frame-bound | Smooth unlocked |
| Live 1080p Elephant, No-Turbo | — | **`60.0 fps` mean, `51.9 fps` 1% low**, `0 >25 ms` (23.3 s) | Locked 60 |
| `bench_mountain_v2`, No-Turbo (`v2_pfini_1`) | — | **`75.5 fps` (`13.25 ms`) mean**, worst frame **`44.30 ms`** (was `64.49 ms`) | −31% worst frame |
| `pool_fini` wait stalls | Sync blocking | **`0.0 ms`** on queued calls (`80/80` queued in benchmark; `120–129` queued vs `1–6` sync in live runs) | Stalls eliminated |
| `dkb.exe` binary size | `221.0 MB` | **`126.6 MB`** | **−42.7%** |

### Key optimizations (all ON by default)

- **Lifter & build defaults** (`recomp/`, `runtime/simd.h`, `runtime/simd_fp.h`, `tools/build_game.py`):
  - XMM2 SIMD lowering for hot NEON paths and `DKB_FAST_FP` + `DKB_FAST_FP_RN` (eliminates strict-IEEE wrapper trampolines).
  - `-O2`, `-ffunction-sections -fdata-sections`, LLD `--gc-sections --icf=safe`, and `--strip-debug` (`.pdata` preserved).
  - Opt-out flags remain available for debugging (`--gen-o1`, `--strict-fp`, `--no-gc-icf`, `--keep-debug`, optional `--pgo-sample PATH`).
- **Kernel & dispatch** (`runtime/kernel.c`, `runtime/dispatch.c`, `runtime/memory.c`, `runtime/svc.c`):
  - Direct virtual-core hand-off at SVC return (`sched_handoff = 1`), spin backoff, and dispatch fast paths.
- **Vulkan memory & sync** (`runtime/vk_memory.c`, `runtime/vk_backend.c`, `runtime/vk_sync.c`, `runtime/vk_texture.c`):
  - Write-watch thaw backoff, fine-grained `gen_lock`, deferred guest texture reads (`nx2_read_nowait = 1`), ahead-of-read write-back copies (`wb_ahead = 1`), and **async `pool_fini`** deferral.
- **Replay & draw path** (`runtime/vk_exec.c`, `runtime/vk_exec_draw.c`, `runtime/vk_pipeline.c`, `runtime/vk_rec.c`, `runtime/vk_usnap.c`):
  - Async replay (`replay_async = 1`), batched ring publish (`rec_batch = 16`), tuned parallel slice threshold (`par_slice_min = 96`), game compute barriers (`cs_barrier = game`), uniform snapshot fast path (`usnap_opt = 1`).
  - Compact `PmKey` / `MemoKey`, redundant bind skips, `cfg_version` caching, and deduplicated `prepare_draw_pipe_miss()` helper.

### Pre-launch settings menu & modernized setup

- **Hardware-accelerated Direct2D + DirectWrite pre-launch menu** (`runtime/launcher_win.cpp`):
  - Warm obsidian, Banandium gold, and emerald Win11 styling with dark titlebar/rounded corners, real 256×256 banana icon from `dkb.exe`, VSync-paced animations, and **zero extra DLLs** (`d2d1.dll` / `dwrite.dll` loaded dynamically).
  - 5 tabs (**Display**, **Graphics**, **Performance**, **Controls & Audio**, **Game**), live DLL/GPU detection (`nvngx_dlss.dll`, FSR 3.1/4, `libxess.dll`), `Reset defaults`, and `Don't show launcher on startup` (hold `Shift` or pass `--launcher` to reopen).
  - Console window and startup splash screen are OFF by default (`console = 0`, `splash = 0`).
- **Modernized installer** (`installer/gui.py`, `installer/update.py`):
  - Matching obsidian/gold theme with header banana icon, Win11 dark titlebar/rounded corners, and in-place updater pointed at `INFINITY99K/dkb-pc-recomp`.

### Compatibility note

- **RecompLauncher support has been removed.** Performance Edition ships its own built-in pre-launch settings menu and standalone installer flow (`DKB-Launcher.exe` / `DKB-Setup.exe`) and is not packaged for RecompLauncher (`recomplauncher.json` and the duplicate `DKB-Recomp.exe` have been stripped).

## Default `dkb.ini` flags

These verified defaults are baked into `runtime/cfg.c` and documented in [`dkb.ini.example`](dkb.ini.example):

```ini
replay_async = 1
rec_batch = 16
par_slice_min = 96
cs_barrier = game
usnap_opt = 1
nx2_read_nowait = 1
wb_ahead = 1
sched_handoff = 1
launcher = 1
console = 0
splash = 0
```

## Installing and updating (Windows)

1. Download `DKB-Launcher.exe` (or `DKB-Setup-<version>-windows.zip`) from the
   [latest release](https://github.com/INFINITY99K/dkb-pc-recomp/releases/latest).
2. Run it in its own folder and select your legally dumped copy of *Donkey Kong Bananza* (**base 1.0.0** or
   **update 3.2.0** — `.nup`, `.nx`, or ExeFS + RomFS folders).
3. The installer compiles `dkb.exe` locally on your machine with all Performance Edition optimizations and defaults
   enabled. Updates recompile only what changed and keep your `profile/` saves and `dkb.ini`.

Set `DKB_NO_UPDATE_CHECK=1` (or uncheck update checks in the launcher) to disable GitHub release checks.
Detailed installer docs: [docs/installer.md](docs/installer.md).

### Linux & macOS (preview)

Linux (`DKB-Setup-<version>-linux-x86_64.tar.gz`, x86-64/aarch64 AppImages) and macOS
(`DKB-Setup-<version>-macos-arm64.zip`) packages build from the same source tree using `setup.sh` / `setup.command`;
see [docs/building.md](docs/building.md) and [docs/installer.md](docs/installer.md). The Direct2D pre-launch menu is
Windows-only (`runtime/launcher_sdl.c` is a no-op stub on other platforms).

## Building from source

With MSYS2 UCRT64 Clang, Ninja, Python 3.12, the .NET SDK, and your own ExeFS/RomFS dump:

```powershell
.venv\Scripts\python tools\build_xlate.py
.venv\Scripts\python recomp\gen.py --exefs <exefs> --out generated\dkb100 --modules main,sdk --patches recomp\patches-dkb100.txt
.venv\Scripts\python tools\dkb_expected.py --exefs <exefs> --name dkb100 --display 1.0.0
.venv\Scripts\python tools\dkb_pack_romfs.py --dir <romfs folder> --out build\extracted\dkb100\romfs
.venv\Scripts\python tools\build_game.py --version dkb100 --expected tools\data\expected-dkb100.json --exefs <exefs> --romfs build\extracted\dkb100\romfs
```

Everything generated stays under `build\` and `generated\`, which git ignores. `16 GB` of RAM plus a page file is the
minimum (`32 GB` comfortable). See [docs/requirements.md](docs/requirements.md) and
[docs/dkb-testing.md](docs/dkb-testing.md).

## How it works

```mermaid
flowchart LR
    subgraph offline["At build time, on your PC"]
        exefs["Your dump: main + sdk<br/>(ARM64)"] --> lifter["Lifter<br/>recomp/"] --> c["C code<br/>(XMM2 + Fast FP)"] --> clang["Clang -O2<br/>+ LLD GC/ICF"] --> exe["dkb.exe"]
    end
    subgraph runtime["At run time"]
        exe --> launcher["Direct2D Launcher<br/>(Windows)"]
        exe --> host["Horizon host<br/>threads, files, audio, input"]
        exe --> nvn["NVN 2 front end<br/>runtime/nvn_*"] --> vk["Vulkan back end<br/>(async replay + pool_fini)"]
        sass["Ampere shaders"] --> lower["Eglantine lowering<br/>Ampere → Maxwell"] --> xlate["Translator<br/>tools/xlate"] --> spirv["SPIR-V"] --> vk
    end
```

More details: [docs/architecture.md](docs/architecture.md), [docs/bananza-shaders.md](docs/bananza-shaders.md), and
[docs/mods.md](docs/mods.md).

## Reporting bugs

Open an issue on [INFINITY99K/dkb-pc-recomp](https://github.com/INFINITY99K/dkb-pc-recomp/issues) with:
- `logs/dkb.log` (especially the version line at the top)
- Your GPU, CPU, RAM, and driver version
- Steps to reproduce (or a bug report zip from `F1 > Menu > Save bug report`)

**Never attach game files, keys, generated code, or screenshots showing game content.** Run
`python tools/check_content.py --staged` before opening any pull request.

## Credits and origin

Performance Edition builds directly on the work of:

- **[Lucas-blip-png/dkb-pc-recomp](https://github.com/Lucas-blip-png/dkb-pc-recomp)** (upstream `v0.7.3` base) and all
  its contributors.
- **[TotK Recomp](https://github.com/valentderah/totk-pc-recomp)** by valentderah (MIT, kept in
  [LICENSE-MIT](LICENSE-MIT)), and the projects it builds on: [LAS Recomp](https://github.com/peiikai/LASRecomp),
  [MacNativeGames](https://github.com/ly05010419/MacNativeGames), [nxnative](https://github.com/seedds/nxnative),
  [SavageWindRecomp](https://github.com/Revivedx/SavageWindRecomp), [Ryujinx](https://github.com/Ryujinx/Ryujinx),
  [deko3d](https://github.com/devkitPro/deko3d), [hactool](https://github.com/SciresM/hactool), and the rest listed in
  [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- **[GRAnimated/DKBananza](https://github.com/GRAnimated/DKBananza)** for symbols and game research.
- **[Eglantine](https://git.eden-emu.dev/Franseven/PokeDinner-a-Eglantine-Fork)** (Eden Emulator Project) for
  Ampere-to-Maxwell shader lowering, and [Mesa NAK](https://gitlab.freedesktop.org/mesa/mesa) for SM70+ encodings.
- **[libvpx](https://chromium.googlesource.com/webm/libvpx)** for VP9 movies and [Switchbrew](https://switchbrew.org)
  for Switch 2 documentation.

## License

DKB Recomp — Performance Edition as a whole is licensed under the [GNU GPL v3 or later](LICENSE) (because it includes
Eglantine's GPL Ampere shader lowering in `runtime/third_party/eglantine/`). Files originating from TotK Recomp retain
their [MIT License](LICENSE-MIT); third-party libraries keep their own licenses
([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)). The license grants nothing for Nintendo's game.

This is an independent, non-commercial fan project, not affiliated with or endorsed by Nintendo. *Donkey Kong Bananza*
and *Nintendo Switch 2* are trademarks of Nintendo.
