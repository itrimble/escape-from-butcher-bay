# Mod engine research

Research date: 2026-12-04. The online sources in section 6 were opened and read, not taken
from search snippets (the one exception is marked). Repo facts come from `REPO_MAP.md`,
`AUDIT_DRIFT.md` and the files named below. Nothing in the game tree was changed for this
note.

## 1. Short answer

Every static-recomp project that ships mods uses two layers:

* a **code layer** that hooks or replaces guest functions at a dispatch boundary, and
* a **data layer** that overlays files on top of the original assets with an explicit
  precedence order.

Both are within reach here. The recompiler already resolves indirect calls through a lookup
chain we own, and the kernel bridge already funnels guest file opens through a single
function. The hard limit is that recompiled code cannot be patched at runtime, so a hook has
to go through the dispatch table or be installed at build time.

## 2. Prior art

### N64Recomp (Zelda 64 Recomp)

* A mod is a self-contained MIPS binary plus a `mod.toml` manifest. It may also ship a patch
  file for the base ROM; two mods carrying patches are marked incompatible.
* Mods are recompiled to native code, either live at game start or ahead of time into a
  dynamic library; the runtime picks `.dll` / `.so` / `.dylib` by platform.
* Hooks: `RECOMP_HOOK("Player_Init")` runs before the target and can read its arguments;
  `RECOMP_HOOK_RETURN` runs after it whatever path it took. Several mods may hook the same
  function, and a function replaced by one mod can still be hooked by another.
* Replacement: `RECOMP_PATCH` with the original signature. Replacing a function the base
  recomp already patched makes the mod fail to load; a forced override exists but is
  discouraged.
* The runtime exposes a common modding API to every mod.

### Dead-Space-2-Recomp

* Hooks are addressed by PDB symbol name: `DS2_HOOK_BEFORE` (may change arguments in
  `c.ctx`, r3-r10 and f1-f13), `DS2_HOOK_AFTER` (result in `c.ctx.r3` / `f1`, entry
  arguments in `c.entry_r` / `c.entry_f`) and `DS2_HOOK_REPLACE` (runs instead;
  `c.call_original()` runs the original).
* Hooks override the game's weak function symbols at link time, so the recompiled game
  objects stay byte-identical with and without mods.
* The mod API exists only in a "mods" build; the normal build contains none of it. Manifests
  are `mods/<name>.toml` and must list every hook the sources use - the build fails otherwise.
* Data layer: loose files overlaid on the disc, plus headers generated from the PDB
  (`ds2_types.h`) with big-endian guest types `ds2::be<T>`, `ds2::gptr<T>` and
  `ds2::guest<T>()`.
* The log lists manifests, active hooks and conflicts; when two mods replace the same
  function or ship the same file, the later one wins and it is logged.

### GURecomp forge-pc (Monster Hunter Generations Ultimate recomp)

* The exe carries a small, permanent mod-host interface (`include/mod_host_api.h`). The
  loader (`forge.dll` / `forge.so`) and every plugin are installed by copying files, so
  they update without rebuilding the game.
* Hooks are addressed by module base plus offset:
  `hook_create(base + 0x1C358, pre, NULL, NULL)`. A pre-hook returns `FORGE_HOOK_CONTINUE`,
  or sets `cpu->r[0]` and returns `FORGE_HOOK_RETURN` to skip the original.
* `hook_override` replaces a function and `call_original` chains to the game's function or
  the next override down. `is_block(addr)` reports whether an address starts a recompiled
  block, which is the precondition for a hook.

### LostOdysseyRecomp

* Data layer first: `mods/<id>/mod.ini`, per-mod `overlay/` files, a top-level overlay, and
  `mod-list.ini` where the first line is the highest priority (`<mod id>=on|off`; bad lines
  and repeated ids are reported).
* Resolution: for each resource the first mod in order that has it wins; unlisted mods follow
  by `priority`, then folder name. `LO_MODS_MODE` selects `combined` (top-level overlay,
  trusted provider, mod folders), `overlay` (same) or `standalone` (trusted provider, mod
  folders, then top-level overlay).
* `api_version` (1 or 2) versions the data contract and is explicitly not a stable binary
  plugin ABI. v2 adds `overlay/` files; a v1-only runtime rejects a v2 manifest instead of
  loading it half-way.
* Identity is a stable key, never a host address: `MakeManifestKey(package, exportIndex,
  object)` for images, a 16-hex fingerprint for textures, the archive member path for text.
  Overlay filenames carry a hash as a lookup convenience; the payload carries the canonical
  key and must match.
* An asset export tool and a Mod Organizer 2 plugin map enabled mods onto the mods folder
  through MO2's virtual file system, so nothing is copied into the game folder.

### OpenSmash-Ultimate

* The closest match to our architecture. The recompiled game reaches a function either
  directly (a C call compiled in) or through the dispatch table (`rt_lookup`: virtual calls,
  function pointers, calls between modules). `rt_hook_function` swaps dispatch entries, so
  those hook with no rebuild.
* Directly called functions need a build-time wrap: `f_X` becomes `rt_lookup(X)` with the
  body kept as `f_X_orig`. That is a recompiler change.
* Inline hooks and code patches are impossible at runtime in recompiled code; they are
  logged and dropped. Data writes work, code writes do nothing.
* A file-rewriting mod needs a hook in the runtime's file reads; a config mod works by
  hooking `get_param_int` / `float` / `int64`.

### xboxrecomp (upstream toolkit: sp00nznet/xboxrecomp, the repo this checkout's CONTRIBUTING.md tells you to clone)

* "Moddability - the output is human-readable C code; you can patch, extend, and improve the
  game" is a stated goal of the toolkit.
* The host supplies `recomp_lookup(xbox_va)` (generated dispatch table) and
  `recomp_lookup_manual(xbox_va)` (hand-written overrides).
* Its own suggested next steps include documenting each game's asset formats, because every
  game has its own.

### Butcher Bay on PC (Ogier)

* The PC game uses Starbreeze's Ogier engine. A GDK and the Ogier editor were released
  (`ogiergdk_riddick_102.exe`, `ogierinstall_103.exe`); the GDK installs over the game
  directory and the editor finds it through `Content\PB.xrg`.
* Levels are compiled with `XWC_Static` (in `System\Win32_x86_Release`) and loaded with the
  in-game console command `map <name>`. The shipped levels are compiled and cannot be opened
  in the editor - only the sample files can.
* ModDB lists no mods for the game (game listing seen in search results; that page was not
  opened), so there is no community mod format to inherit.

## 3. What this repo already exposes

* Indirect calls resolve through a chain we own: `RECOMP_ICALL` in
  `xboxrecomp/templates/runtime/recomp_types.h:1397` tries `recomp_lookup_manual`, then
  `recomp_lookup`, then `recomp_lookup_kernel` (lines 1407-1409). The hand-written override
  table is `src/recomp_manual.c:837` and is consulted first.
* So any *indirect* guest call (vtable slot, function pointer) can be intercepted today without
  regenerating guest C. Directly called guest functions are ordinary C calls and cannot be
  hooked at runtime - the same limit OpenSmash documents.
* Every guest file open funnels through one place: `xbox_NtCreateFile`
  (`xboxrecomp/src/kernel/kernel_file.c:266` on Win32, `:1180` on POSIX), with
  `xbox_NtReadFile` at `:399` and `:1276`. `xbox_NtOpenFile` and `xbox_IoCreateFile`
  both delegate to `xbox_NtCreateFile` (lines 1820-1832), and path translation happens inside it.
  One overlay layer there covers every guest asset read.
* There is no mod host yet: no `mod_host`, `modapi` or `mod_api` symbol exists in `src/`
  or `xboxrecomp/`.
* `AGENTS.md` records "State / save - no owner yet", so a mod layer that persists state needs
  an owner before it grows.

## 4. What that implies for our mod engine

1. Two layers, one manifest. Code hooks and asset overrides are separate mechanisms; a single
   per-mod manifest lists both and the loader validates it before anything is applied.
2. Hook at the dispatch chain, never inside `src/recomp/gen/`. Generated guest C then stays
   byte-identical, which also keeps the map and the audit valid.
3. Prefer hooks to replacement. Several mods may hook one function; a replacement conflict
   should be reported, and ideally refuse to load, rather than silently letting the last win.
4. Decide early whether "any function can be hooked" is a promise. Direct calls need
   dispatch wrappers from the recompiler, which is a different project from the loader.
5. Keep the host interface small and permanent; ship the loader and mods as copied files.
   The opt-in `src/recomp_profile.c` (CMake option `RECOMP_CALL_PROFILE`, CMakeLists.txt:185) is the existing precedent for a build-time switch.
6. Version the data contract and identify resources by a stable key - archive member path or
   content fingerprint - never by host address.
7. Make precedence explicit and logged: list order, then priority, then folder name; report
   every conflict on one log line.
8. Guest types: an original Xbox title has no PDB, so struct headers would come from the
   recomp symbol table or a guest VA map. Dead-Space-2's big-endian `be<T>` / `gptr<T>`
   pattern is the model to copy.
9. Mods must not ship game code or assets - the stance the toolkit README takes.

## 5. Not verified

* Whether the Xbox disc's asset containers match the PC Ogier ones (the GDK references
  `Content\PB.xrg`; the Xbox build was not checked).
* Which guest code path actually opens game data on the Xbox build, and whether it goes
  through `xbox_NtCreateFile` or a custom loader.
* Whether the toolkit's recompiler can emit dispatch wrappers for chosen functions without
  regenerating everything (OpenSmash needed recompiler changes for this).
* No hook-overhead number was measured; the sources describe trampoline cost qualitatively.

## 6. Sources

* N64 Recomp modding: https://hackmd.io/@Wiseguy/HyhUXwiV0
* Dead-Space-2-Recomp modding doc: https://github.com/bifftannen1/Dead-Space-2-Recomp/blob/main/docs/MODDING.md
* GURecomp forge-pc: https://github.com/GURecomp/forge-pc
* LostOdysseyRecomp modding API: https://github.com/freefrank/LostOdysseyRecomp/wiki/Modding-API
* LostOdysseyRecomp Mod Organizer 2 page: https://github.com/freefrank/LostOdysseyRecomp/wiki/Mod-Organizer-2/fa46cdbeff24097fa97022bba8908368802e8d0e
* OpenSmash-Ultimate Skyline plugin notes: https://github.com/OpenSmash-Ultimate/OpenSmash-Ultimate/blob/main/docs/SKYLINE.md
* xboxrecomp toolkit: https://github.com/sp00nznet/xboxrecomp
* Riddick University, building your first level (Ogier editor, XWC_Static): https://www.moddb.com/games/the-chronicles-of-riddick-escape-from-butcher-bay/tutorials/riddick-university-building-your-first-level

## The overlay resolver, and the one seam it needs

`src/mod_overlay.c` resolves a guest-relative path against an overlay directory: keys are
case-folded, separators are normalised, and `.`/`..`, absolute paths and drive letters are refused.
It has no game dependencies and is covered by `tests/test_mod_overlay.c`, which builds standalone:

```sh
/usr/bin/clang -Wall -Wextra -I src -o /tmp/test_mod_overlay src/mod_overlay.c src/mod_catalog.c tests/test_mod_overlay.c
/tmp/test_mod_overlay        # OK (0 failures)
```

The wiring point is `xbox_translate_path()` in `xboxrecomp/src/kernel/kernel_path.c`. After the
`translate:` label builds `host_path_buf` from `remainder`, the overlay can substitute:

```c
const char *overlay_root = getenv("RECOMP_MOD_OVERLAY");
if (overlay_root && mod_overlay_init(overlay_root) == 0) {
    char candidate[1024];
    if (mod_overlay_resolve(remainder, candidate, sizeof candidate))
        /* replace host_path_buf with candidate, log "[PATH] overlay ..." */;
}
```

The substitution must happen after the directory-creation block, so the base install still
materialises its own folders; only an existing overlay file changes the answer. That wiring is not
applied yet because it changes every asset open in the game and needs a run on the target box to
confirm the title still boots and streams, which is the next step rather than a blind edit.

### Wiring verified on omarchy (2026-12-05)

The hook call first landed in the Win32 half of `kernel_file.c`, which POSIX builds compile out —
the resolver was present in the binary and never called. It now sits in the POSIX `NtCreateFile`
after `posix_obj_path`, which is the path Linux and macOS take.

Three cases, `build-overlay` on the omarchy box, 55 s each:

| case | `[OVERLAY] enabled` | overlay hits | `[FILE]` opens | faults |
|---|---|---|---|---|
| `RECOMP_MOD_OVERLAY` unset | 0 | 0 | 539 | 0 |
| empty overlay directory | 1 | 0 | 539 | 0 |
| one disc asset and one cached asset | 1 | 4 | 530 | 0 |

The fourth case's hits, from `/tmp/overlay-case-real.log`:

```
[OVERLAY] D:\Content\PB.xrg -> /tmp/mod-test/content/pb.xrg
[OVERLAY] D:\Content\FONTS\TEXT.XFC -> /tmp/mod-test/content/fonts/text.xfc
[OVERLAY] D:\Content\Fonts\Text.xfc -> /tmp/mod-test/content/fonts/text.xfc
[OVERLAY] Z:\FileCache\Content\Fonts\Text.xfc -> /tmp/mod-test/content/fonts/text.xfc
```

The last line is the cache-shadowing case: the title reads the font from `Z:\FileCache`, and the
overlay wins over the cached copy as intended. The run presented frames (`[PB] present callback`)
and climbed depth batches with no faults, so the overlay path does not disturb streaming.
`RECOMP_OVERLAY_DEBUG=1` additionally logs every candidate with its disposition and access mask,
which is how the read-only gate was confirmed.

### First visible mod (2026-12-05)

The overlay was proved end to end by swapping the font set: every `.xfc` under
`Content/Fonts` replaced by a copy of `Palatino.xfc` in the mod folder. The title screen's
"Press START" renders in serif with the overlay and in the original sans face without it; the text
region differs in 41% of its pixels. Six font opens were redirected, including the
`Z:\FileCache\Content\Fonts\Text.xfc` read, so the cache-shadowing rule works on a real asset.
Evidence, recipe and both crops: `pipeline/mod-overlay/first-visible-mod/`.

### Multi-mod loader (2026-12-05)

`RECOMP_MODS_DIR` names a folder of mods, and a `mods/` folder beside the executable is used when
it exists; `RECOMP_MOD_OVERLAY` still serves one overlay directory on its own. Each mod is a
folder with a `mod.ini` and either a `files/` tree or root-relative paths:

```ini
# mods/alpha/mod.ini
name = Alpha HUD
version = 0.1
enabled = true
priority = 10
force = false
```

Accepted keys are `name`, `version`, `enabled`, `priority` and `force`. A missing `mod.ini` means
the folder is not a mod. Load order is `load_order.txt` first (one folder name per line), then
higher `priority`, then folder name. Files are walked once per mod and claimed in that order on a
case-folded key, so the walk and the guest path share the same normalisation and traversal guards
as the single-directory resolver. A key that a later mod also provides logs a conflict and keeps
the earlier mod's file; `force` on the winner is recorded in the log.

Smoke boot on omarchy (`build-overlay`, 45 s), `/tmp/mods-test` holding `alpha` (priority 0,
`pb.xrg` and `fonts/text.xfc`), `beta` (priority 5, `force`, `pb.xrg`) and `off` (`enabled = false`):

```
[OVERLAY] mod off disabled
[OVERLAY] CONFLICT content/pb.xrg: beta vs alpha (force, beta wins)
[OVERLAY] loaded 2 mods, 2 files (1 conflicts)
[OVERLAY] D:\Content\PB.xrg -> /tmp/mods-test/beta/files/content/pb.xrg
[OVERLAY] D:\Content\FONTS\TEXT.XFC -> /tmp/mods-test/alpha/files/content/fonts/text.xfc
[OVERLAY] D:\Content\Fonts\Text.xfc -> /tmp/mods-test/alpha/files/content/fonts/text.xfc
[OVERLAY] Z:\FileCache\Content\Fonts\Text.xfc -> /tmp/mods-test/alpha/files/content/fonts/text.xfc
```

Eight present callbacks, no GL or Mesa errors, no fault lines, and no game process left running.
The unit test covers `enabled = false`, priority ordering, `load_order.txt` overriding priority,
the conflict decision, directory-open refusal and the single-directory environment variable:
`tests/test_mod_overlay.c` prints `OK (0 failures)`.
