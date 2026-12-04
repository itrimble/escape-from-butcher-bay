Three independent passes reviewed this tree. Everything below was
checked against the static scan before it was recorded.

**Method.** Two read-only audit agents swept the hand-written sources in parallel
(one hunting duplicate and parallel helpers, one hunting boundary leaks and
ownership conflicts), and two local models (`halogen-qwen3.8-flash-next`,
`glm-flash-fast`) were asked to attack the finished scan's findings. Claims the
scan could not settle were tested directly - raw-text search, `--probe`, reading
the definitions - and the outcome is recorded here.

### 5.1 Confirmed by an agent and by the static scan

- **GL and Metal backends duplicate the same helpers.** The agent named 18
  same-named helpers; the scan independently finds 7 byte-identical bodies
  (`rect_union`, `mark_target_dirty`, `target_guest_repurposed`, `hash_bytes`,
  `yuv_to_argb`, `vis_write_guest_report`, `vsh_attr_elem_bytes`) and lists the rest
  under 2.3. A fix applied to one backend silently misses the other.
- **The NV2A replay and pushbuffer-test APIs have no caller** (1.1);
  `--probe nv2a_pb_replay_set_active` and `--probe nv2a_pb_test_set_active` agree.
- **`nv2a_hook_init` is never installed by this game** - zero code references, only
  READMEs and its own header (1.4). The register model in `xboxrecomp/src/nv2a/` is
  dead weight for this title, which is why its handlers sit in 1.11.
- **`xbox_DirectSoundCreate` is referenced only by `xboxrecomp/tests/audio_mixer`** (1.3),
  so `xboxrecomp/src/audio/` has no production consumer today.
- **Kernel to GPU coupling**: `kernel_bridge.c` calls `xbox_VideoPlayFile` and
  `nv2a_pb_exec.c` includes `../d3d/d3d8_swizzle.h` (3.1, 3.2).
- **`apu` reaches into `nv2a` only for `qemu_shim.h`** (3.1).
- **`video` and `usb` both call into `input`** (3.1).
- **Nine GPU files live in `xboxrecomp/src/kernel/`** (3.3).

### 5.2 Agent findings the scan does not measure

- **Conflicting register constants.** `NV097_CLEAR_SURFACE` is `0x1D94` in
  `nv2a_regs.h` and `nv2a_pb_exec.c` but `0x01D0` in `nv2a_pgraph_d3d11.c`;
  `NV097_SET_COLOR_CLEAR_VALUE` differs the same way. A name scan cannot see this,
  and the correct value needs a human decision.
- **The 72-byte scene-stamp format is defined twice** - in
  `src/nv2a_metal_frame_marker.h` and in `tools/mac/scene_provenance.py`. The scan
  only sees the cross-reference (1.4).
- **`nv2a_pb_test.c` is compiled into the shipping `xbox_nv2a` archive** while all
  three of its entry points are dead (1.1).
- **The game hook API is split across unrelated files**: `xbox_HostWindowRegister*Hook`
  is declared in `video_player.h` and implemented in `fb_present_sdl.c`.
- **`BURNOUT3_*` include guards** survive in toolkit headers, so "which project owns
  this file?" is still ambiguous in eight of them.

### 5.3 Model cross-check: claims that were tested

- *"The register handlers are dispatched through a macro-built table."*
  **Correct, and it invalidated 18 dead-code rows.** `nv2a_core.c:684` builds its
  dispatch table with `LNAME##_read` / `LNAME##_write`, so no source line ever
  names `pmc_read`. The audit now parks every symbol whose name matches an invoked
  macro's paste shape in 1.11 instead of calling it dead.
- *"The `apu_shim.h` stubs may be macro-generated."* **Not supported.** A raw-text
  search finds no occurrence outside the header, and the header contains no `##`;
  the 23 stubs are genuinely unreferenced (1.2).
- *"Test-only APIs may be public API."* **A judgement call, not a scan result** - which
  is why they are listed separately in 1.3.
- *"The duplicated Python helpers may be intentional."* **Possible.** 2.1 reports the
  overlap; whether `tools/mac/` scripts should share a helper is a design decision.

### 5.4 Gaps these passes named that this audit does not cover

- **Parallel save/snapshot state.** The renderer has depth-snapshot, present-copy and
  seed helpers (`src/nv2a_metal_depth_copy.h`, `nv2a_metal_present_copy.h`,
  `nv2a_metal_seed.h`); whether they form one save path is undecided, and a mod
  engine needs exactly one.
- **Allocation ownership across the guest/host boundary, teardown, and thread or timer
  ownership** - not analysable by a name and body scan.
- **API/ABI stability and mod entry points**: no mod engine exists yet, so there is
  nothing to audit.
- **Duplicated tables rather than functions** (texture-format tables, key-binding
  defaults). 2.1-2.3 compare function bodies and names only. A targeted search for
  `static inline` min/max/clamp/lerp helpers in `src/` found none; renamed helpers
  under 40 tokens are not compared at all.
- **Generated guest C** is scanned for references but never parsed, so duplicates
  inside it are invisible.