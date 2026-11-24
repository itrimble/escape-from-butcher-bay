# Courtyard depth investigation, 2026-11-23

The Xemu reference shows floor at the bottom of the courtyard image. The
recompiled game shows a black band there. The captures are not synchronized,
so comparisons are visual and do not prove identical draw state.

- W-depth, normal comparisons: the band persists in the fresh-frame capture,
  `m4max-cap-fresh-window-nov23-20261123-141918.log`.
- `RECOMP_NV2A_DIAG_DEPTH_ALWAYS=1`: floor appears in
  `m4max-depth-always-20261123.png`, but character heads and other geometry
  render incorrectly. This changes all resident depth comparisons and can
  affect visibility queries; it is not a fix.
- `RECOMP_NV2A_W_DEPTH_QUANTIZE=1`: applying Xemu-style D24 quantization to
  the experimental W-depth shader leaves the band in
  `m4max-depth-quantize-20261123.png`. Only W-depth draws use this experiment.
- `RECOMP_NV2A_DIAG_EQUAL_LEQUAL=1`: replacing resident `EQUAL` comparisons
  with `LEQUAL` leaves the band in `m4max-equal-lequal-20261123.png`.

Each experiment was run separately with `RECOMP_NV2A_W_DEPTH_EXPERIMENT=1`;
the switches are disabled by default. Capture manifests and logs use the same
tags as the images. None establishes a root cause or validates a production
fix. The offscreen diagnostic runs are not performance benchmarks.

## Resolution (2026-11-23, later same day)

**Root cause identified and fixed.** Riddick renders the courtyard in multiple
passes with mismatched `SET_SURFACE_CLIP_*` rectangles:

- Pass 1 (Z-prepass, draws 1..88): `SET_SURFACE_CLIP = 640x480+0+0`, `GL_LEQUAL`,
  depth write enabled.
- Pass 2+ (shadow volumes & lighting, draws 506..962+): `SET_SURFACE_CLIP = 639x479+0+0`
  (and smaller local-light subrects), `GL_EQUAL`, depth write disabled.

`use_target()` previously updated `glViewport` and `surface_size` to the clip
rect (`639x479` vs `640x480`) instead of keeping the viewport fixed at the full
surface dimensions and clipping with `glScissor`. Large foreground floor
triangles crossing the bottom clip edge (`y=479`) were clipped against different
frustum planes in Pass 1 vs Pass 2, shifting interpolated 24-bit depth/W by
±1–2 units and failing `GL_EQUAL` across the entire foreground floor strip
(`y=432..478`).

**Fixes applied:**
- `src/nv2a_gl.c`: Keep `glViewport` and `surface_size` fixed at
  `(target->tex_w, target->tex_h)` and apply `SET_SURFACE_CLIP_*` solely via
  `glScissor` (`set_scissor_clip`). Enable perspective W-depth by default when
  `depth_on` is true on 24-bit fixed-point zeta surfaces (`RECOMP_NV2A_W_DEPTH=0`
  disables).
- `src/nv2a_vsh_glsl.c`: Emit `invariant gl_Position;` on non-TF vertex shaders.

**Verified:**
- `m4max-cap-vp-scissor-fix-20261123-151320.log`: `0/3` bottom band, continuous
  floor across `y=425..478` (`14.3..10.3`).
- `m4max-cap-final-windowed-60fps-20261123-153216.log` /
  `m4max-courtyard-fixed-60fps-20261123.png`: `0/13` bottom band, 13/13 distinct
  frames, clean character lighting, sustained 60.00 fps median (`48/49` samples
  at 59.94–60.10 fps) in windowed Metal.
