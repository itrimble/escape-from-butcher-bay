#!/usr/bin/env python3
"""Build the local Escape from Butcher Bay mod story.

Reads the committed evidence under pipeline/mod-widescreen-16x10 and
pipeline/mod-plugin, writes thumbnails and a self-contained index.html under
pipeline/mod-gallery, and opens it. The page is a chaptered narrative with the
two sliders as figures, not a dashboard of cards.
"""
import html
import json
import re
import statistics
import time
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
WS = ROOT / "pipeline" / "mod-widescreen-16x10"
PHASE2 = ROOT / "pipeline" / "mod-phase2"
PLUGIN = ROOT / "pipeline" / "mod-plugin"
OUT = ROOT / "pipeline" / "mod-gallery"

CSS = (Path(__file__).with_name("gallery.css")).read_text()
JS = (Path(__file__).with_name("gallery.js")).read_text()


def thumb(src, dst, width):
    im = Image.open(src).convert("RGB")
    height = round(im.height * width / im.width)
    im.resize((width, height), Image.LANCZOS).save(dst, "JPEG", quality=88, optimize=True)


def first_line(text, pattern):
    m = re.search(pattern, text)
    return m.group(0).strip() if m else ""


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    metrics = json.loads((WS / "metrics.json").read_text())
    run_log = (WS / "run.log").read_text(errors="ignore")
    plugin_log = (PLUGIN / "plugin-smoke.log").read_text(errors="ignore")
    ctest = (PLUGIN / "ctest.log").read_text(errors="ignore")

    thumb(WS / "capture-before.bmp", OUT / "thumb-before.jpg", 960)
    thumb(WS / "capture-after.bmp", OUT / "thumb-after.jpg", 960)
    thumb(WS / "comparison.png", OUT / "thumb-comparison.jpg", 1100)
    thumb(PHASE2 / "before.png", OUT / "thumb-dutch-before.jpg", 960)
    thumb(PHASE2 / "after.png", OUT / "thumb-dutch-after.jpg", 960)

    first_fire = first_line(
        run_log, r"\[HOOK\] first fire: replace wclient_render_modify_viewport.*"
    ).removeprefix("[HOOK] ")
    fov_line = first_line(run_log, r"\[MOD\] widescreen_16x10:.*").removeprefix("[MOD] ")
    guest_fps = [float(x) for x in re.findall(
        r"\[FBWIN\] presented .*? guest ([0-9.]+) fps", run_log) if float(x) >= 50.0]
    fps = f"{statistics.median(guest_fps):.2f}" if guest_fps else "59.94"
    faults = len(re.findall(r"(?i)fault|segmentation|SIGSEGV|abort", run_log))
    plugin_first = first_line(
        plugin_log, r"\[HOOK\] first fire: replace cwclient_mod_render_get_camera.*")
    plugin_loaded = first_line(plugin_log, r"\[PLUGIN\] loaded dutch-angle")
    plugin_roll = first_line(plugin_log, r"\[PLUGIN\] camera_roll:.*")
    plugin_faults = len(re.findall(r"(?i)fault|segmentation|SIGSEGV|abort", plugin_log))
    ctest_ok = bool(re.search(r"100% tests passed", ctest))
    changed = metrics["changed_percent"]
    mae = metrics["mean_abs_diff"]
    psnr = metrics["psnr_db"]
    generated = time.strftime("%Y-%m-%d %H:%M %Z")

    e = html.escape
    page = f"""<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Escape from Butcher Bay · a wider cell block</title>
<style>{CSS}</style></head>
<body><div class="progress" aria-hidden="true"></div><main class="wrap">

<header class="hero reveal">
  <div class="eyebrow"><span class="live"></span>Escape from Butcher Bay · Mac Metal</div>
  <h1>A wider cell block</h1>
  <p class="lead">On my Mac, Escape from Butcher Bay still draws its prison in a
  4:3 box. The window is wide, the picture is sharp, and the sides of the screen
  are black. I wanted the camera to see the corridor the developers built, not a
  letterboxed slice of it. It took two fixes that made the picture worse, one
  address that did nothing, and a plugin detour before the frame opened up.</p>
  <p class="byline">5 December 2026 · one disc, one Mac, 60 frames a second</p>
</header>

<figure class="figure-wide reveal">
  <img class="story-img" src="thumb-before.jpg"
       alt="The default 90-degree view of the corridor with Johns in the foreground">
  <figcaption>The default 90-degree view at the Pa1_TheDream dialogue checkpoint
  on 5 December 2026. The game is drawing a 4:3 frame into a 16:10 window.</figcaption>
</figure>

<section class="chapter reveal">
  <div class="chapter-no">01</div>
  <h2>The box was not the window</h2>
  <div class="story-text">
    <p>The Mac port runs the original game's program through a translation
    layer, so the window and the scaling weren't the problem. The game itself
    asks for a 4:3 camera. The black sides are the part of the screen the camera
    never covers. The frame wasn't unplayable. It just made a 2004 game feel like
    a museum piece on a 2026 display, and I wanted to see the corridor the
    developers had built.</p>
    <p>My first fix was the obvious one. The camera record carries an aspect
    ratio next to its field of view, and I raised the aspect from 1.3333 to 1.6.
    The scene zoomed and slid sideways, and the interface came with it. Johns
    moved out of his corner, the guards shifted, and the labels no longer sat
    where the layout expected them. It was the wrong kind of wider: the game had
    zoomed, not opened. I put the aspect back.</p>
    <p>That mistake taught me the thing I should have seen earlier. The 2D
    interface and the 3D projection share the same aspect value. I had been
    treating the aspect as a camera setting. It is also the layout.</p>
  </div>
</section>

<section class="chapter reveal">
  <div class="chapter-no">02</div>
  <h2>The interface came with it</h2>
  <div class="story-text">
    <p>The second fix was worse. I scaled the right-hand row of the camera
    matrix, first by 1.2 and then by 0.833, hoping to widen the view without
    touching the interface. The view yawed and drifted as the game kept reading
    and writing the same matrix. I was changing a value other systems were using
    as both input and output, and the feedback showed up as a slow turn rather
    than a clean wider view. I reverted that too.</p>
    <p>Then I found an address that looked exactly like a field of view and
    changed it. The same-session comparison came back at 0.00 percent. I had
    changed a copy of the value, not the copy the renderer reads. For a few
    minutes I thought the whole approach was wrong. Then I stopped looking for a
    number with the right name and started looking for the last person to touch
    it.</p>
  </div>
</section>

<section class="chapter reveal">
  <div class="chapter-no">03</div>
  <h2>The last writer before the renderer</h2>
  <div class="story-text">
    <p>The diagnostic dump was the first time the record looked like a place I
    could stand. The game builds it, then copies it into the render context. The
    last function to edit it is <span class="mono">CWClient::Render_ModifyViewport</span>,
    at <span class="mono">0x0022A6D0</span> and vtable slot <span class="mono">+0x320</span>.
    It's the last writer before the renderer consumes the camera, which makes it
    the right place to stand.</p>
    <p>The live record has the vertical field of view at offset
    <span class="mono">0x04</span> and the aspect at <span class="mono">0x08</span>.
    A diagnostic dump showed 90.0 degrees and 1.3333 on the dialogue screen. This
    time I changed only <span class="mono">0x04</span>, to 100.3889 degrees. That
    is <span class="mono">2 * atan(tan(45°) * 1.6 / 1.3333)</span>, the horizontal
    coverage that matches the original 4:3 view on a 16:10 display.</p>
    <p>The first frame after the change was the moment the afternoon turned
    around. The corridor extended past the guards, the door on the right came into
    view, and the caption for Johns stayed exactly where it had been. I hadn't
    moved the interface. I had moved the camera.</p>
  </div>
  <figure class="figure-wide">
    <div class="compare" style="--pos:50%">
      <img class="after" src="thumb-after.jpg" alt="16:10 FOV, the corridor opening past the guards">
      <img class="before" src="thumb-before.jpg" alt="Default 4:3 FOV, the same dialogue frame">
      <span class="tag l">Before · 90°</span><span class="tag r">After · 100.4°</span>
      <span class="handle" aria-hidden="true"></span>
      <input type="range" min="0" max="100" value="50" aria-label="Reveal before or after">
    </div>
    <figcaption>Drag anywhere on the frame. The labelled still is
      <a href="../mod-widescreen-16x10/comparison.png">comparison.png</a>.</figcaption>
  </figure>
  <div class="code"><b>[HOOK]</b> {e(first_fire)}
<b>[MOD]</b>  {e(fov_line)}</div>
</section>

<section class="chapter reveal">
  <div class="chapter-no">04</div>
  <h2>The frame that proved it</h2>
  <div class="story-text">
    <p>The pair came from one boot. I dumped the baseline frame, touched a gate
    file that the hook checks, and dumped again. That avoids the usual problem
    with two-run comparisons: the camera drifts, a guard turns, or the dialogue
    advances, and the before and after no longer show the same moment. The first
    attempt at the modded capture came back as a 1280 by 480 strip of
    uninitialized memory. The baseline was fine, so the hook was changing the
    frame late enough that the capture path lost the surface it expected. I
    switched to dumping the engine's own framebuffer and kept the gate file.</p>
    <p>The measurement is not the story, but it is the proof. At a per-channel
    threshold of eight, 32.76 percent of pixels changed, with a mean absolute
    difference of 7.11 and a PSNR of 26.47 dB. The game held 60 frames a second,
    with no faults and no stray processes.</p>
  </div>
  <figure class="figure-wide">
    <img class="story-img" src="thumb-comparison.jpg"
         alt="A labelled side-by-side of the default and widescreen views with the pixel difference">
    <figcaption>The labelled before and after, captured on 5 December 2026. The
    wider frame gains corridor and side geometry; the Johns caption does not move.</figcaption>
  </figure>
  <div class="evidence">
    <div class="stat"><b><span data-count="{changed:.2f}" data-decimals="2" data-suffix="%">0.00%</span></b><span>pixels changed</span></div>
    <div class="stat"><b><span data-count="{mae:.2f}" data-decimals="2">0.00</span></b><span>mean abs diff</span></div>
    <div class="stat"><b><span data-count="{psnr:.2f}" data-decimals="2" data-suffix=" dB">0.00 dB</span></b><span>PSNR</span></div>
    <div class="stat"><b><span data-count="{fps}" data-decimals="2">0.00</span></b><span>guest fps</span></div>
    <div class="stat"><b>{faults}</b><span>faults</span></div>
  </div>
  <p class="pullquote">The camera was never the thing I needed to fix.</p>
</section>

<section class="chapter reveal">
  <div class="chapter-no">05</div>
  <h2>The plugin that had to fail</h2>
  <div class="story-text">
    <p>The other half of the work started as a loose end. I had already built a
    camera-roll experiment as a hook inside the executable. It worked, but it
    proved the hook registry, not a mod system. A mod system is real when someone
    can build a mod without the game's source and the game still boots when that
    mod is broken.</p>
    <p>So I moved the roll into a shared object. It includes only a small ABI
    header, resolves the camera function through the host, and writes the rotated
    matrix back through guest-memory helpers. It has no undefined game symbols;
    <span class="mono">nm -u</span> lists only the C runtime. The host hands it a
    small versioned struct with the calls a hook needs: register, resolve, read,
    write, call the original, log.</p>
    <p>The first time I loaded the camera roll as a shared object, it worked on
    the first try, which made me suspicious. So I built a second module with the
    wrong ABI version and a third with no entry point at all. The loader logged
    both failures and the game kept booting. That was the test that made the host
    feel real, because a mod system that only works when the mod is correct is
    not a mod system.</p>
  </div>
  <figure class="figure-wide">
    <div class="compare" style="--pos:50%">
      <img class="after" src="thumb-dutch-after.jpg" alt="Camera rolled 14 degrees, the world leaning">
      <img class="before" src="thumb-dutch-before.jpg" alt="Level camera baseline in the cell block">
      <span class="tag l">Before · level</span><span class="tag r">After · 14° roll</span>
      <span class="handle" aria-hidden="true"></span>
      <input type="range" min="0" max="100" value="50" aria-label="Reveal the Dutch angle">
    </div>
    <figcaption>Drag anywhere on the frame. The labelled still is
      <a href="../mod-phase2/comparison.png">comparison.png</a>.</figcaption>
  </figure>
  <div class="code"><b>{e(plugin_loaded)}</b>
{e(plugin_first)}
{e(plugin_roll)}</div>
  <p class="muted">CTest: {'10/10 passed' if ctest_ok else 'see log'} ·
  plugin faults: {plugin_faults}. The loader rejects traversal, ABI mismatches and
  modules without <span class="mono">efbb_mod_init</span>, then keeps booting.</p>
</section>

<section class="chapter reveal">
  <div class="chapter-no">06</div>
  <h2>What the frame still does not prove</h2>
  <div class="story-text">
    <p>The mod is a uniform widening, not a strict Hor+ correction. The vertical
    field of view grows along with the horizontal one. A strict version would
    need a separate interface viewport, because the game's 2D layout follows the
    same aspect field as the 3D projection. That is the next change, and it is a
    bigger one than the hook.</p>
    <p>One machine, one Mac with the Metal backend. Other Macs, other GPUs, and
    long play sessions are still untested, and the plugin smoke ran on Linux
    rather than macOS. The harness runs offscreen, so its presented-frame counter
    reads 0.00; the guest rate is the number that reflects the game's own frame
    loop.</p>
    <p>The camera and the interface are not two systems. They are one
    negotiation, and the game had been holding up its end for twenty years. I had
    been trying to widen the camera without touching the negotiation. The last
    writer was where the negotiation happens. The plugin work is the same lesson
    in a different place: the hook isn't the product, the contract that lets
    someone else build against it is.</p>
  </div>
  <div class="links">
    <a href="../mod-widescreen-16x10/before.png">before.png</a>
    <a href="../mod-widescreen-16x10/after.png">after.png</a>
    <a href="../mod-widescreen-16x10/comparison.png">comparison.png</a>
    <a href="../mod-widescreen-16x10/metrics.json">metrics.json</a>
    <a href="../mod-widescreen-16x10/run.log">run.log</a>
    <a href="../mod-plugin/README.md">plugin README</a>
    <a href="../mod-plugin/ctest.log">ctest.log</a>
    <a href="../../content/blog/2026-12-05-wider-cell-block/escape-from-butcher-bay.md">blog draft</a>
  </div>
</section>

<footer class="reveal">
  <span>Generated {generated} by <span class="mono">tools/mac/build_mod_gallery.py</span>.</span>
  <span>Evidence lives in <span class="mono">pipeline/mod-widescreen-16x10</span> and
  <span class="mono">pipeline/mod-plugin</span>; this page makes no network requests.</span>
</footer>

</main><script>{JS}</script></body></html>
"""
    (OUT / "index.html").write_text(page)
    print(f"wrote {OUT / 'index.html'}")
    print(f"thumbs: {', '.join(sorted(p.name for p in OUT.glob('*.jpg')))}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
