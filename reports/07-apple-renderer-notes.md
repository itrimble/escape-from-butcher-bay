# Apple Renderer Notes — provoking vertex, border addressing, lines

Reviewed against `src/nv2a_gl.c` on 2026-11-21, after the game was confirmed running in xemu.
Three claims were put forward; each is checked against the code and then against a measurement,
because a correct observation about the spec is not the same as a live defect in this title.

---

## 1. Provoking vertex — real gap, does not bite this title

**Claim (confirmed).** `glProvokingVertex` appeared nowhere in the tree. Desktop GL defaults to
`GL_LAST_VERTEX_CONVENTION`; D3D and the NV2A take the first vertex for flat shading. Any
flat-shaded draw would therefore read its per-triangle colour and normal from the wrong corner.

**Measurement.** The NV2A method histogram for the yard scene contains **no `0x1D78`** — the title
never sends `SET_SHADE_MODE` — so it draws with D3D's default, `D3DSHADE_GOURAUD`. Smooth
interpolation is what it wants, and the defect cannot fire.

**Change.** `glProvokingVertex(GL_FIRST_VERTEX_CONVENTION)` is now set at context creation,
guarded by `GL_ARB_provoking_vertex` / `GL_VERSION_3_2`. Measured after: frame mean 14.09 → 14.40,
centre region 10.0 → 10.3, which is noise. Kept because it is the hardware's convention and costs
nothing, but it is not a fix for anything currently visible.

## 2. Border addressing — collapsed, and not currently reachable

**Claim (confirmed).** `texture_wrap()` maps modes 1 and 2 correctly, mode 3 and 5 to
`GL_CLAMP_TO_EDGE`, and **mode 4 (clamp-to-border) also to `GL_CLAMP_TO_EDGE`**, discarding the
guest's packed border colour. The CPU rasteriser in the toolkit does test `addr_u == 4`
(`nv2a_pb_exec.c:1351`); the GL renderer does not.

**Measurement.** The combiner-reject counters in the yard capture report `border=0`, and the
batches do not reject for border reasons. The title is not using mode 4 in this scene.

**Why it is still worth doing.** On Apple hardware there is no sampler-side border: MoltenVK does
not expose `VK_EXT_custom_border_color`, and xemu's own Vulkan run logs
`Warning: extension not available: VK_EXT_custom_border_color`. GLES 3.0 has no
`CLAMP_TO_BORDER` either. The portable answer is the one proposed: do the addressing in the
shader — repeat/mirror by hand, then an explicit border test against the packed colour. That works
on both ES 3.0 and Apple's GL 4.1, and removes a dependency the Metal stack cannot satisfy at all.

## 3. Quads and lines — quads already right, lines declined

**Quad expansion is already done on the CPU** (`src/nv2a_gl.c`, prim 5/6 → triangles), so the
geometry-shader problem xemu hit on MoltenVK does not apply here.

**Lines are not.** Primitives 2–4 fall through to `default: return 0` and are declined to the CPU
rasteriser rather than expanded to `GL_LINES`. The gameplay profile shows `raster=0.00 ms`
(`[PB] interval raster=0.00 ms scanout copy=0.02 ms`), so no line geometry is currently costing
anything. Adding the expansion is cheap and removes a silent fallback, but it is housekeeping, not
a performance item.

**Depth.** The per-pixel depth trick xemu needed (`gl_FragCoord.z * clipRange.y`, plus the
`dFdx`/`dFdy` slope) is only required for the geometry-shader path we do not use.

## What is not transferable

VMA memory hints, portability-subset plumbing and the bundled ICD are Vulkan bookkeeping with no
counterpart here. The one principle worth carrying over is the Apple unified-memory one: xemu
switches Mac allocations to `VMA_MEMORY_USAGE_AUTO` to avoid host↔device staging copies. Our
texture uploads are roughly 10% of the nv2a thread, so any path that stages through an extra copy
is the same class of win — worth looking at once the correctness work is finished.

## Effect on the character-lighting bug

None of the three explains it. The chain we have is:

- vertex colour arrives white (`RECOMP_NV2A_DEBUG_CHAN=2` → centre 255.0);
- the combiner's own stage output is already black on the characters (`DEBUG_CHAN=3`);
- their stage-0 texture is a normal map;
- the world, which does not use those stages, lights correctly.

Provoking vertex would matter if the title drew flat — it does not. Border addressing would matter
if mode 4 were in use — it is not in this scene. Line expansion is unrelated.

So the remaining difference is still inside the generated combiner for the dot-product stages, and
the recommendation stands: replace the generator with xemu's `psh.c` emission rather than continue
diffing two hand-written implementations one experiment at a time.
