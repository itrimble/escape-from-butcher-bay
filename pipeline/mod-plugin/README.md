# Code-mod plugin loader — test and smoke evidence

The `camera_roll` proof now lives outside `EscapeFromButcherBay` as
`mods/dutch-angle/dutch_angle.dylib` (`.so` on Linux). It links only libc/libm;
the host hands it an `EfbbModApi` and it resolves and hooks
`CWClient_Mod::Render_GetCamera` through that struct.

## ABI

`src/efbb_mod_api.h` version 1:

- `api_version`, `register_hook`, `resolve_symbol`, `guest_ram_base`
- `read_guest`, `write_guest`, `guest_esp`, `current_va`, `call_original`, `log`
- required `efbb_mod_init(const EfbbModApi *, const char *mod_dir)`, optional
  `efbb_mod_shutdown(void)`

`src/mod_plugin.c` resolves `plugin = <name>` strictly inside the mod folder,
appends `.dylib`/`.so`, checks the ABI, looks up `efbb_mod_init`, and logs a
failure without aborting the boot. Unload calls `efbb_mod_shutdown` then
`dlclose`.

## CTest

`ctest --test-dir build` on the Mac: **10/10 passed**, including
`mod_plugin`. That test builds a real test module, loads it through the loader,
checks before/replace/after registration and dispatch, rejects an ABI mismatch,
rejects a module without `efbb_mod_init`, rejects a `../` traversal, and checks
`efbb_mod_shutdown` runs before unload.

## Smoke boot (omarchy, Linux .so)

`mods/dutch-angle` enabled, `mods/widescreen-16x10` disabled:

```
[OVERLAY] mod widescreen-16x10 disabled
[PLUGIN] loaded dutch-angle
[OVERLAY] code plugins: 1 loaded, 0 failed
[OVERLAY] loaded 1 mods, 0 files (0 conflicts)
  [WARP] scene ready -> Pa1_TheDream (req 1) frame 1906
[HOOK] first fire: replace cwclient_mod_render_get_camera @ 0x00188870 (dutch-angle)
[PLUGIN] camera_roll: camera 0x00F7E36C rolled 14.0 degrees
```

0 fault lines, 0 stray `EscapeFromButcherBay` processes. The full log is
`plugin-smoke.log`.

## Build

```sh
cmake --build build --parallel 1
ctest --test-dir build --output-on-failure
```

The shared object is a build artifact and is git-ignored; the source and
manifest are committed. Rebuilding produces `mods/dutch-angle/dutch_angle.dylib`
on macOS and `.so` on Linux. The plugin has no undefined game symbols
(`nm -u` shows only libc).
