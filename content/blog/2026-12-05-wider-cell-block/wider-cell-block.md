---
project: Escape from Butcher Bay
title: "Escape from Butcher Bay: a wider cell block"
summary: "The Mac port now draws a 16:10 camera without stretching its interface, and the Linux profile shows the next wall is the CPU vertex path."
format: longform
stats: Widescreen diff = 17.35% | Central 4:3 = 5.58% | HUD shift = 0 px | Mac rate = 60.44 fps | Shoulder diff = 9.18% | omarchy rate = 6.0 fps
---

On my Mac, Escape from Butcher Bay still drew its prison inside a 4:3 box. The window was wide, the picture sharp, and a strip of black sat on each side. I wanted the corridor the designers built, not a museum specimen. After a day of false starts, the camera now sees the full width of a 16:10 screen and the interface stays where it was. The same day produced a second camera add-on, a profile of the Linux port's six-frame wall, and a release process that turns the work into this post.

I own the original disc. The port is how I keep the game on a machine I actually use, and I want it to look like the game I remember. That's the tension in every change I make to it: the port is a translation, and the original is the thing I am arguing with.

## The box was the camera

The Mac port runs the original program through a translation layer, so the window and the scaling were not the problem. The game asks for a 4:3 camera. The black sides are the part of the screen the camera never covers. The 4:3 frame wasn't unplayable. It made a 2004 game feel like a museum piece on a 2026 display, and I wanted to see the corridor the developers had built.

My first fix was the obvious one. The camera record carries an aspect ratio next to its field of view, and I raised the aspect from 1.3333 to 1.6. The scene zoomed and slid sideways, and the interface came with it. Johns moved out of his corner, the guards shifted, and the labels no longer sat where the layout expected them. It looked like a stretched camera, not a wider one. It was the wrong kind of wider: the game had zoomed, not opened. I put the aspect back.

That mistake taught me something I should've seen earlier. The 2D interface and the 3D projection share the same aspect value. I'd been treating the aspect as a camera setting. It's also the layout.

The second fix was worse. I scaled the right-hand row of the camera matrix, first by 1.2 and then by 0.833, hoping to widen the frustum without touching the interface. The view yawed and drifted as the game kept reading and writing the same matrix. I was changing a value that other systems were using as both input and output, and the feedback showed up as a slow turn, not a clean wider view. I reverted that too.

Then I found an address that looked exactly like a field of view and changed it. The same-session comparison came back at 0.00 percent. I'd changed a copy of the value, not the copy the renderer reads. For a few minutes I thought the whole approach was wrong. Then I realized I'd been looking for a number with the right name instead of the copy the renderer actually reads. That was the most useful failure of the day, because it forced me to look for the last person to touch the value.

## The last writer, and the number that had to change

The diagnostic dump was the first time the record looked like a place I could stand. The game builds it, then copies it into the render context. The last function to edit it is `CWClient::Render_ModifyViewport`, at `0x0022A6D0` and vtable slot `+0x320`. It's the last writer before the renderer consumes the camera, which makes it the right place to stand.

The live record has the vertical field of view at offset `0x04` and the aspect at `0x08`. A diagnostic dump showed 90.0 degrees and 1.3333 on the dialogue screen. This time I changed only `0x04`.

The value isn't a guess. For a 16:10 display, the horizontal field of view that matches the original 4:3 horizontal coverage is `2 * atan(tan(45°) * 1.6 / 1.3333)`, which comes out at 100.3889 degrees. Microsoft's [projection transform notes](https://learn.microsoft.com/en-us/windows/win32/direct3d9/projection-transform) describe how the horizontal and vertical fields of view relate to the viewport dimensions, and that relationship is what the number follows.

Changing only the field of view widened the picture, but it also grew the vertical view. The guard at the door got taller in the frame, and the ceiling gained space it did not need. That is a uniform widening, not a correction. The fix I wanted was stricter: keep the vertical framing exactly as shipped, and put the extra degrees on the horizontal axis only.

That is a different calculation. The tangent of half the original vertical angle is fixed. Solving for the horizontal angle at the new aspect gives the number above. The plugin writes the aspect first, then the field of view, and the pair is idempotent: the next frame reads its own output and computes the same value. The frame after the change showed the corridor extending past the guards, the door on the right coming into view, and the caption for Johns staying exactly where it had been.

The plugin isn't a host hook. It's a shared object built from `mods/widescreen-16x10`, and it links no game symbols. `nm -u` lists only the C runtime and `libm`. It receives a versioned table with the calls a hook needs: register, resolve, read and write guest memory, call the original, and log. The host keeps the path inside the mod folder and refuses a bad ABI version or a missing entry point without taking the game down with it.

## The interface stays in its box

The wider 3D frame is only half of the job. The presenter stretches the game's 640 by 480 buffer to the 16:10 display, so anything drawn in that buffer after the 3D scene is stretched by the same 1.2. The interface would have been 20 percent too wide if I'd left it alone.

The correction is small. In the Metal vertex path, I multiply the 2D draw's horizontal position by `(4/3) / aspect` about the screen centre, which is 0.8333 at 1.6. The presenter then stretches it by 1.2, and the two cancel. The HUD sits in a centered 4:3 safe area, at its original size, with the new corridor visible on either side.

The proof is a same-boot pair at the `Pa1_TheDream` checkpoint. The before frame is the unmodified 4:3 image, placed in the middle of a 768 by 480 canvas with 64-pixel pillarbox bars. The after frame is the modded buffer, stretched by the same 1.2 the display applies. The total pixel change is 17.35 percent. Inside the central 4:3 window it is 5.58 percent, most of that from resampling the interface. The new side bands change by 82.7 percent on the left and 69.7 percent on the right. The Johns caption's bounding box has the same width and the same vertical position in both images, which is the part I cared about. The guest held 60.44 frames a second after the flip, with one 53.8-frame dip while the render target was reallocated.

![A labelled before-and-after of the 4:3 and strict Hor+ 16:10 views, with the central 4:3 area unchanged](widescreen-comparison.png)

*The 4:3 original and the strict Hor+ 16:10 frame from one boot at Pa1_TheDream on 5 December 2026. The side bands gain corridor; the central window and the Johns caption keep their place.*

<video controls preload="none" playsinline aria-label="Edited comparison of the 4:3 and 16:10 views" poster="/assets/2026-12-05/wider-cell-block-blog-square-poster.png"><source src="/assets/2026-12-05/wider-cell-block-blog-square.mp4" type="video/mp4">Your browser cannot play this video.</video>

*An edited comparison of the same frame, rendered on 5 December 2026. The left side is the 4:3 original; the right is the strict 16:10 frame; the wipe is an edit, not a gameplay recording.*

## A second add-on, and a loader that survives bad ones

The other half of the work started as a loose end. I'd already built a camera-roll experiment as a hook inside the executable. It worked, but it proved the hook registry, not a mod system. A mod system is real when someone can build a mod without the game's source and the game still boots when that mod is broken.

So I moved the camera roll out, and then the widescreen change followed it. The loader reads `plugin = <name>`, keeps the path strictly inside the mod folder, checks the ABI version, and looks up the entry point with `dlsym`. A missing file, a bad version, a missing symbol, or a path that escapes the folder logs a failure and lets the game boot. The [dlopen manual](https://man7.org/linux/man-pages/man3/dlopen.3.html) covers the sequence.

The first time I loaded the camera roll as a shared object, it worked on the first try, which made me suspicious. So I built a second module with the wrong ABI version and a third with no entry point at all. The loader logged both failures and the game kept booting. The test suite covers before, replace and after dispatch, the ABI mismatch, the missing entry point, and a `../` traversal. CTest reports 10 out of 10 passing.

The third module is a shoulder camera. It replaces `CWClient_Mod::Render_GetCamera` at `0x00188870`, calls the original, and moves the returned camera-to-world matrix's translation along the camera's own right and up axes. The offsets are 0.75 and 0.25 world units, tunable through the environment. The 2D interface does not move because it is not part of the camera matrix. The isolated pair at the same checkpoint changes 9.18 percent of the pixels, and the window held 60.13 frames a second after the flip.

The first version of that module ran at 44.9 frames a second, not 60. The camera function is called many times per frame, and the hook checked its gate file with a system call on every call. Checking the file every 64 calls put the rate back at 60. The fix is small, but it's the kind of thing a frame-rate claim hides: the mod was doing the right thing to the camera and the wrong thing to the scheduler.

![A labelled before-and-after of the shipped camera and the shoulder camera at the same dialogue frame](shoulder-comparison.png)

*The shipped camera and the shoulder-camera offset from one boot at Pa1_TheDream on 5 December 2026. The world shifts left and up; the Johns caption and the Help prompt stay on their screen anchors.*

## The other machine has a different wall

The Mac is the fast machine. The Omarchy desktop with a Radeon RX 6600 XT is the one I wanted to measure, because its desktop OpenGL build is the portable path. It reaches the `Pa1_PrisonArea` tutorial with the player view and the journal prompt, and the window holds 30 to 33 frames a second there. At 1600 by 1000 the same scene falls to 18 or 19, because the renderer declines enough batches to the software rasterizer that 16 raster threads take 81 percent of the CPU.

The opening corridor is worse. `Pa1_TheDream` ran at 6.0 frames a second, close to the 7.5 I had measured before. A 20-second per-thread sample says the `nv2a` thread is 87 percent of one core. Of every two seconds, the CPU vertex transform takes 1.15 to 1.23 seconds, and texture decode takes another 0.67. The rasterizer is only 2 to 3 percent there. The batch line says `gpu_vsh=0`: not one batch used the GPU vertex path, even though every batch reached the GPU.

That's the next fix, and it's bigger than the camera. The vertex work should be on the graphics card, not on the pushbuffer thread. Enabling that path is worth more than any more tuning of the present loop. After it, the texture decode and the fullscreen raster declines are the next two walls. I didn't have `perf` on that box, so the profile is from `/proc` samples and the engine's own phase timers; the `eu-stack` sampler was blocked by the kernel's ptrace setting. The number is still a number I can point at.

![The Pa1_PrisonArea tutorial on the Omarchy desktop with the journal prompt and the player view](omarchy-gameplay.png)

*The Pa1_PrisonArea tutorial on the Omarchy desktop on 5 December 2026, cropped from the 765 by 976 window to the 4:3 game content. The journal prompt and the subtitle are the interface that has to survive the wider render.*

## The work after the work

The change isn't finished when the frame looks right. The repository now runs three checks on every pull request: the generated source map has to match the tree, every external add-on has to compile against the public mod interface and link no game symbols, and the toolkit's Python suite has to pass. The first run of that suite was 982 tests with seven skipped. A bug fix branches as `fix/<slug>`, uses a template that asks for the reproduction, the cause, the narrow fix and the evidence, and merges only with the checks green. The policy is in the repository's agent notes, not in my head.

The full game can't build on a hosted runner because the disc image and the generated guest code are not in the repository. That build is a manual or tag job on a self-hosted Mac runner with the game files mounted, and it uploads the binary and the add-ons as artifacts. The release job also has a content step: it can capture a gameplay clip, render the comparison animation, check this post, and leave an X draft for review. It doesn't publish anything by itself. The blog and the social post are outputs of the same evidence, not a separate retelling from memory.

That matters more than it sounds. The old version of this post described a uniform widening and promised a strict one. The strict version is what shipped. A pipeline that keeps the text, the frames, the measurements and the post in one place is how the next version avoids making the same promise twice.

## What the frames do and do not prove

The widescreen pair is from one Mac with the Metal backend, at one checkpoint. The 60.44 and 60.13 readings are the guest loop, not a measured display refresh; the harness runs offscreen, so its presented-frame counter reads zero. Other Macs, other GPUs, and a long hand-played session are still untested. The Linux add-ons build as shared objects, but the 4:3 interface correction is wired into the Metal vertex path only; the desktop OpenGL path still needs it. The Linux profile is one box, one driver, and one scene, and the six-frame reading is the small-window opening, not a fullscreen average.

The camera and the interface aren't two systems. They're one negotiation, and the game had been holding up its end of it for twenty years. I'd been trying to widen the camera without touching the negotiation. The last writer was where the negotiation happens. The plugin work is the same lesson in a different place: the hook is not the product; the contract that lets someone else build against it is.

The next change is the GPU vertex path on the Linux build, so the vertical field of view can stay where it is while the horizontal one grows and the frame rate stops paying for it. That will be harder than this one.

## Sources

- [Microsoft, Projection Transform (Direct3D 9)](https://learn.microsoft.com/en-us/windows/win32/direct3d9/projection-transform), read on 5 December 2026. I used the relationship between the viewport aspect and the horizontal and vertical fields of view.
- [Wikipedia, Field of view](https://en.wikipedia.org/wiki/Field_of_view), read on 5 December 2026, for the distinction between horizontal and vertical coverage.
- [Linux man-pages, dlopen(3)](https://man7.org/linux/man-pages/man3/dlopen.3.html), read on 5 December 2026, for the load, symbol lookup and close sequence.
- [Linux man-pages, proc_pid_stat(5)](https://man7.org/linux/man-pages/man5/proc_pid_stat.5.html), read on 5 December 2026, for the per-thread `utime` and `stime` fields used in the Omarchy profile.
