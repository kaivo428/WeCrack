<div align="center">

# WeCrack

**Unlock WeMod / Wand Pro for free. Native, single-file, no runtime.**

[![version](https://img.shields.io/badge/version-2.0-1dd1a1)](https://github.com/kaivo428/WeCrack/releases/latest)
[![platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-2d3436)](https://github.com/kaivo428/WeCrack/releases/latest)
[![build](https://img.shields.io/badge/built%20with-C%2B%2B%20%2F%20ImGui%20%2F%20DX11-00cec9)](#build-from-source)

![WeCrack](docs/preview.png)

</div>

## What it is

WeCrack unlocks WeMod / Wand Pro: it removes the 2-hour daily trainer limit, unlocks Pro
features, themes and the in-overlay Precision Controls, strips the in-app and in-overlay ads, and
keeps trainers injecting, all while leaving WeMod's own integrity fuse enabled so the client
validates legitimately.

**v2.0 is a ground-up rewrite** of the original C# / WPF app into native C++. One self-contained
`WeCrack.exe`, no .NET runtime, no self-extraction, built on [Dear ImGui](https://github.com/ocornut/imgui)
over DirectX 11. See [What's new in v2.0](#whats-new-in-v20).

## Quick start

1. Download **`WeCrack.exe`** from the [latest release](https://github.com/kaivo428/WeCrack/releases/latest).
2. Close WeMod, then run `WeCrack.exe`. There is nothing to install; it's a single portable binary.
3. Hit **Verify** to confirm it found your install, then **Install patch**.
4. Launch WeMod. Pro is unlocked.

To revert at any time, open WeCrack and hit **Uninstall**; it restores the original files from
the backups it made.

> If WeCrack v1.x is already working for you, there is no need to update unless a WeMod release
> breaks the unlock. v2.0 changes how WeCrack ships and how resilient it is; the unlock result is
> the same.

## Screenshots

| Launch | Dashboard |
|:---:|:---:|
| ![splash](docs/splash.png) | ![dashboard](docs/preview.png) |

## Features

- **Verify**: locates the install (registry, then `%LocalAppData%\WeMod` / `Wand`, then manual
  override), picks the highest `app-*` version folder, reads Electron's integrity fuse and the
  stored asar hash straight out of `Wand.exe`, inspects the auxiliary service, and reports the
  exact state: `CLEAN`, `READY`, `PATCHED`, or `MIXED`.
- **Install**: backs up `Wand.exe`, `app.asar` and `WandAuxiliaryService.exe`; applies the JS
  patch set to the asar; recomputes every file offset and per-file integrity record; writes the
  new asar header hash back into `Wand.exe` (fuse stays **ENABLED** so the check passes honestly);
  and neutralizes the auxiliary service's client-integrity gate so trainers inject. Fully
  reversible, and self-heals a half-applied or outdated install.
- **Uninstall**: restores all three files from the `.orig` backups.
- **Freeze WeMod version** *(optional toggle, experimental)*: applies two extra JS patches that
  no-op WeMod's self-updater, so a future WeMod release can't silently replace the patched app out
  from under you. Opt-in, persisted, applied on the next Install. Game and trainer data still
  update normally. **Untested:** this is implemented and the patches apply cleanly, but it has not
  yet been verified against a live WeMod update, so it may not work.

All file work runs on a background worker thread, so the UI never blocks. Everything the dashboard
shows (version, file sizes and hashes, fuse state, archive-hash match, service state) comes from
a live read of the install, not a cached guess.

## What's new in v2.0

The v1.x line was C# / WPF, shipped as a .NET single-file `WeCrack.exe` that self-extracted its
runtime to `%TEMP%` on launch. That extraction step was the root of the "Unknown Hard Error"
startup crashes some users hit. v2.0 removes the entire class of problem:

- **Native, single file, zero runtime.** One ~4.6 MB `WeCrack.exe` with the static CRT. No .NET,
  no `%TEMP%` extraction, no apphost, so no extraction-time startup crash, instant launch, tiny
  download.
- **Decoupled, self-updating patches.** The JS patches now live in [`patches.json`](patches.json)
  and are fetched from GitHub at install time (see below) instead of being compiled into the exe.
  WeMod breaks a pattern, push one JSON file, every user is fixed on their next run, no new
  release.
- **Freeze WeMod version** toggle (new in v2.0, experimental and not yet verified against a live
  WeMod update).
- **The service patch is done semantically, not by byte signature.** It reads
  `WandAuxiliaryService.exe`'s metadata through `IMetaDataImport2`, finds the integrity gate by its
  managed shape, and neutralizes it by rewriting the method in place, so it survives WeMod
  reshuffling the assembly, the same robustness dnlib gave the C# build.
- **New ImGui / DX11 interface:** the dashboard, activity log, integrity readout and animated
  branding shown above.

## Decoupled, self-updating patch set

The fragile part of any WeMod crack is the JS patches, which drift whenever WeMod reshuffles its
bundles. Those patches are no longer baked into the binary; they live in
[`patches.json`](patches.json). At install time WeCrack:

1. fetches the latest `patches.json` from this repo over HTTPS (`source: online`),
2. falls back to a copy cached under `%LocalAppData%\WeCrack` (`source: cached`),
3. and finally to the copy bundled inside the exe if there's no network (`source: bundled`).

`patches.json` also maps the current WeCrack version in its `weCrackVersion` field. The footer
shows which source is active and flags an update when that `weCrackVersion` is newer than the
running build. When WeMod breaks a pattern, updating `patches.json` on `main` fixes every user on
their next Install, no rebuild, no re-download; bumping `weCrackVersion` there is what surfaces the
"update available" notice to existing installs.

## Compatibility

Tested against **WeMod / Wand 12.82.0** on Windows 10/11 x64. WeCrack discovers whatever `app-*`
version is installed; a WeMod update only breaks the unlock if it changes one of the patched code
paths, in which case the engine fails loudly (it refuses to apply a patch set that no longer
matches) and the fix ships through `patches.json`.

## Build from source

Requires CMake 3.21+, Visual Studio 2022 with the Desktop C++ workload, the Windows 11 SDK, and
the .NET Framework SDK component (provides `cor.h` + `mscoree.lib` for the metadata reader used by
the service patch).

The build tree is `out/` rather than `build/` so it doesn't collide with the `Build/` output
folder on case-insensitive Windows filesystems.

```powershell
cmake -S . -B out -G "Visual Studio 17 2022" -A x64
cmake --build out --config Release --parallel
cmake --install out --config Release --prefix .   # -> Build\WeCrack.exe
```

A console harness, `core_selftest`, exercises the whole engine (metadata reader, asar round-trip,
regex patches, service patch) against the live install **without modifying it**:

```powershell
./out/Release/core_selftest.exe
```

## Source layout

- `WeCrack/core/` holds the UI-agnostic engine:
  - `wand_install`: install discovery, fuse + stored-hash read/write on `Wand.exe`
  - `asar`: Electron archive read/write with full offset + per-file integrity recompute
  - `patches`: the regex patch model and the online/cached/bundled loader
  - `service_patch`: `IMetaDataImport2` metadata reader + in-place IL method rewrite
  - `http` (WinHTTP), `sha256` (CNG), `crack_service` (Verify / Install / Uninstall orchestration)
- `WeCrack/menu.cpp`: layout, controls, dialogs, animations. `WeCrack/icons.cpp`: stroke icons.
  `WeCrack/session.cpp`: drives the model from the engine on a worker thread. `WeCrack/main.cpp`:
  Win32 + DirectX 11 host, embedding fonts, banner and icon via `WeCrack/assets.rc`.
- `WeCrack/vendor/`: Dear ImGui and nlohmann/json (header-only), both MIT.

## Troubleshooting

- **It crashes or does nothing on launch.** v2.0 removed the .NET extraction crash class, so this
  is almost always your antivirus quarantining a single binary that patches another app, or a
  Windows build older than 10 1607. Check your AV quarantine / add an exclusion, and confirm
  `winver` is Windows 10 1607+ or Windows 11 x64.
- **"Could not find WeMod."** Use the manual override to point WeCrack at your WeMod / Wand folder.
- **A WeMod update broke the unlock.** Re-run **Install**; if a newer `patches.json` is live it's
  fetched automatically. If Verify reports `MIXED`, hit **Uninstall** then **Install** to self-heal.

## Licenses

Third-party: [Dear ImGui](WeCrack/vendor/imgui-1.91.9b/LICENSE.txt),
[Inter](WeCrack/assets/LICENSE.txt), [IBM Plex Mono](WeCrack/assets/IBMPlexMono-OFL.txt).
