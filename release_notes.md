# ScummVM UWP Launcher 2026.4.1.x

**The classic adventure engine, on Xbox and Windows.**

ScummVM lets you play over 300 classic graphic-adventure games — Monkey
Island, Day of the Tentacle, Sam & Max, Curse of Monkey Island, Indiana Jones
and the Fate of Atlantis, Broken Sword, Simon the Sorcerer, the Kyrandia
trilogy and many more — right on your Xbox console or Windows machine, with
full gamepad support.

ScummVM UWP Launcher is a **single standalone UWP app** with its own libretro
frontend (SDL2 + Mesa OpenGL/D3D12 + XAudio2) loading the official ScummVM
libretro core directly — no RetroArch dependency and full coexistence with any
existing RetroArch installation on your Xbox. The app registers its own
`scummvm:` URI protocol for compatible launchers and frontends.

## What's New

- **ScummVM `2026.4.1git` core (buildbot nightly 2026-12-24)** — updated from
  `2026.3.1git` to the latest ScummVM 2026.4.x upstream codebase, bringing new
  engines, game support and bugfixes.
- **Updated datafiles & themes (`scummvm.zip`)** — refreshed from the matching
  2026-12-23 buildbot bundle (`hollywood.dat`, `igor.tbl`, updated EMI/Grim/WME
  shaders and all themes including `GameOptions_Misc`).
- **Standalone single-app frontend** — loads `scummvm_libretro.dll` directly
  with hardware-accelerated OpenGL rendering via Mesa D3D12, XAudio2 audio and
  Xbox gamepad support.
- **Xbox tile launch hardened** — launches reliably directly from the Xbox
  dashboard tile (not just debugger F5), with automatic version-gated
  re-staging of `LocalState\system` on upgrades.
- **Gamepad-first UX** — every menu and game is playable with the Xbox
  controller (Left Stick / D-Pad cursor, LB/RB mouse clicks, RT fine control,
  Select virtual keyboard, Start ScummVM GUI).
- **Clean quit to dashboard** — exiting ScummVM returns straight to the Xbox
  dashboard.
- **`scummvm:` URI activation** — compatible frontends can launch a game or
  ScummVM target with `cmd`, optionally return through `launchOnExit`, and
  request termination with `forceExit`. Warm game switching is not yet supported.
- **Automatic version sync** — app version tracks the shipped core's
  `display_version` (`2026.4.1.<build>`).

## Installation

1. Download `scummvm-uwp_2026.4.1.x_x64.zip`.
2. Extract it.
3. Install the `.msix` / `.appx`:
   - **Windows** — sideloading requires Developer Mode
     (Settings → Privacy & security → For developers).
   - **Xbox** — enable Developer Mode + Device Portal, then install through
     the portal (upload the package in **Apps** → **Add** → **Deploy**).
4. Launch **ScummVM UWP Launcher** from the tile, wait for the automatic
   datafiles staging, add your game folder and play.

## Controls (quick reference)

| Input | Function |
|-------|----------|
| **Left Stick / D-Pad** | Move mouse cursor |
| **A** | Space (interact) |
| **B** | Enter (confirm) |
| **X** | F5 in-game menu |
| **Y** | Escape (back / cancel) |
| **LB** | Left mouse click |
| **RB** | Right mouse click |
| **RT** | Cursor fine control |
| **Select** | Virtual keyboard |
| **Start** | ScummVM launcher / GUI |

Full reference and cursor options: [docs/CONTROLS.md](docs/CONTROLS.md).

## Requirements

- Xbox Series X|S / Xbox One (Developer Mode), or Windows 10/11 (x64 only).
- Game data files (GOG / Steam / original CDs) — ScummVM never ships game data.

## Notes & Limitations

- **x64 only** — ARM/ARM64/x86 not supported (Xbox Series is x64).
- Save / load via ScummVM's own save system (persisted in `LocalState\saves`).
- Fully coexists with a real RetroArch install on the same Xbox (separate
  package identity and `LocalState`). Only this app's `scummvm:` protocol is
  registered; no `retroarch:` or `scummvm-core:` protocol is registered.
- Protocol cold launch is covered, but warm activation does not yet switch to a
  second `cmd` target while a game is already running.
- Physical USB mouse support on Xbox is currently paused / experimental (see
  `docs/DISCOVERIES.md` §21).

## Links

- [ScummVM](https://www.scummvm.org/)
- [ScummVM core docs (libretro)](https://docs.libretro.com/library/scummvm/)
- [Source & issues](https://github.com/marcelofrau/scummvm-uwp)
