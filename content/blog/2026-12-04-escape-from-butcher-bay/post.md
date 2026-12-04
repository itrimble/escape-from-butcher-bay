---
project: Escape from Butcher Bay
title: Butcher Bay Stops Crashing on Linux, and Its 60 FPS Was Fake
summary: My Linux build of Escape from Butcher Bay no longer crashes in the first level, but the smooth frame rate I'd measured there was one picture repeated, and the real speed is under two frames a second.
format: longform
category: games
stats: Old path in level = 60 flips, 0 new frames | Fixed path in level = 1.77 new fps | Overflow = 1,228,800 B into 926,720 B | Final run = 170 s, 0 crashes
---

My Linux build of Escape from Butcher Bay no longer crashes when it loads the first level. It had been dying on the way in, every single time, and I spent two days blaming the graphics driver for it. Both bugs turned out to be in my own renderer. The same session took away a number I liked: the smooth frame rate I'd measured in that level was one picture shown over and over. The level runs at under two frames a second, and this time I have screenshots of it drawing.

## The 60 frames that were one frame

I warp straight into The Dream, the tutorial level, with a launch flag so I don't have to play through the intro every time. On the old renderer, the one that uses the mobile flavour of OpenGL (GLES), the warp worked and the window kept ticking along at sixty flips a second. That looked like a healthy baseline to measure the new renderer against.

It wasn't. The game's present log prints two numbers every ten seconds: how often the display flipped, and how often the picture actually changed. I added that second figure after learning the hard way that a cutscene can flip sixty times over a single frame. On the old path, from the moment the level was ready, every sample read the same: `present 60.00 fps, content 0.00 fps`. Nine samples in a row, about sixty flips a second each, zero new frames in all nine.

So the sixty was a stale buffer. The old path kept presenting a picture that never updated, and I could have measured against it all week and felt good about any number the new renderer produced.

| What ran | The Dream | What it means |
|---|---|---|
| GLES, the old path | 60.00 flips/s, 0.00 new frames/s | one picture, flipped sixty times a second |
| Desktop GL before the fix | SIGSEGV on entering the level, twice | crashed before drawing a frame |
| Desktop GL after the fix | 1.77 new frames/s, 0 crashes, 0 GL errors | slow, but every frame is new |
| Mac Metal path, 27 November sweep | 59.94 presented fps | different machine and renderer; a present rate, not a content-change count |

<video controls preload="none" poster="/assets/2026-12-04/butcher-bay-flips-vs-new-frames-20261204-poster.png" width="1080"><source src="/assets/2026-12-04/butcher-bay-flips-vs-new-frames-20261204.mp4" type="video/mp4"></video>
*A chart rendered in Remotion on 4 December 2026 from the game's own present log: flips against new frames on the old GLES path and the fixed desktop GL path. It's a chart, not a screen recording, and every number on screen comes from that log.*

![A flat brown game window from Escape from Butcher Bay on Linux, every pixel the same color](butcher-bay-gles-stale-frame-20261204.png)
*The game window inside The Dream on the old GLES renderer, captured on 4 December 2026 at 11:46 on my Linux desktop. Every pixel in the game area is the same brown (RGB 68, 57, 45). This is what was being flipped sixty times a second.*

## Two crashes, both mine

The new renderer uses desktop OpenGL 4.6 through Mesa's radeonsi driver on an RX 6600 XT, because desktop GL can read depth and stencil values back with an ordinary call. On GLES that needs an extension, [NV_read_depth_stencil](https://registry.khronos.org/OpenGL/extensions/NV/NV_read_depth_stencil.txt), which radeonsi doesn't expose. On desktop GL, though, the game crashed with a segmentation fault every time the level loaded.

The first fault was a buffer that was too small. When the game draws something that only touches the stencil buffer, my renderer still marks the whole 640 by 480 surface as needing a depth export, and skips the step that sizes the buffer for that export. A stopped run in gdb showed exactly that: `export_fixed_depth` called for 640 by 480 from `sync_depth`, with no depth surface attached. The export wrote 1,228,800 bytes into a buffer that held 926,720.

The second was a setting I'd left switched on. Uploading the game's depth and stencil data means telling OpenGL how wide each row of the incoming data is, because it arrives with its own spacing. That's `GL_UNPACK_ROW_LENGTH`, and per [the Khronos reference page](https://registry.khronos.org/OpenGL-Refpages/gl4/html/glPixelStore.xhtml), any value above zero sticks around and changes how every later upload walks through memory. My strided uploads set it to 1,280 and never put it back. The next upload came from a tightly packed 640-wide buffer, Mesa obeyed the leftover 1,280, and it read past the end of my buffer inside `glTexSubImage2D`. Mesa was doing exactly what I told it.

![The Starbreeze Studios logo in the Escape from Butcher Bay game window during boot](butcher-bay-desktop-gl-precrash-frame-20261204.png)
*The Starbreeze boot logo from an early desktop GL build, captured on 4 December 2026 at 11:55, the same minute that run's log ended in a core dump. The boot looked fine; the crash came when the level loaded.*

## Proving it without the game

I didn't want to fix this by vibes, so both faults got tests that don't involve the game. The row-length one is a 70-line program: it brings up the same headless desktop GL context, creates a 640 by 480 depth-stencil texture, and uploads from a tight 1,228,800-byte buffer. I ran it three ways on the same driver today. With the row length left at zero the upload succeeds and reports no error. Set correctly to 640, it also succeeds. Set to 1,280, the value my renderer had left behind, the upload segfaults and the program exits 139.

A second program, 145 lines, exercises packed depth-stencil uploads, readbacks and stencil blits as four separate modes, so a crash names the failing call. All four modes came back clean on the same driver. That's how I ruled the driver out: the basic paths are fine, and it was the state my renderer handed over that broke them.

## What the fixed build actually does

After both fixes I ran the build for 170 seconds, about 110 of them inside the level. It booted, warped into The Dream, and kept going: no segmentation fault, no GL errors, no "readback failed" or "stamp failed" lines. One draw took the slow ordered path during boot and none did in the level.

In the level it held 1.75 to 1.80 new frames a second across ten ten-second samples, 1.77 on average, with flips and new frames matching exactly. That's slow. But every one of those frames was new, which is more than the old path ever managed in there.

![A dark interior in the Escape from Butcher Bay game window with a gantry, silhouetted structures and a white Help prompt](butcher-bay-dream-inlevel-frame-65s-20261204.png)
*The game window 65 seconds into a run in The Dream on 4 December 2026, cropped to the game area. A lattice gantry and blocky structures are drawn in the upper half, with the game's Help prompt on the right. The rest of the frame is near black.*

![The same dark interior with a small round button icon beside the Help prompt](butcher-bay-dream-inlevel-frame-85s-20261204.png)
*The same view 20 seconds later, captured on 4 December 2026. Nothing has moved, because the camera hasn't, but a round button icon has appeared beside the Help prompt. The picture does update. The screenshot run held 1.50 to 1.55 frames a second, a little slower than the final 1.77.*

Now I know where the time goes, roughly. About 1,400 draws go through the renderer for each frame, and each one logs about 0.3 ms of preparation and tidy-up work. Multiply those and you get 420 ms, which is most of the 570 ms a frame takes at 1.77 frames a second. The card sat between 17 and 26 percent busy in ten one-second samples, and the desktop was 97 percent idle throughout. Nothing here is short of headroom, so the frame is spending its time waiting.

The readback counters point the same way: 48,641 depth readbacks and 87,809 stencil readbacks over the run, with nothing deferred. Each of those is the renderer asking the card for an answer and waiting for it before it can carry on. That's a lead, not a diagnosis, and I haven't profiled which draws need it yet.

## Correcting yesterday's 50 frames a second

[Yesterday's entry](/escape-from-butcher-bay/2026-12-03/) said the first level went from about 2 frames a second to about 50, with the caveat that the captured frame looked like a menu. I went back to that log. The 50 was real new frames, not a flip rate; content and flips matched at 50.0 to 50.5. But that run didn't use the warp, the level files it opened belong to the game's opening area rather than The Dream, and it ran the older GLES renderer. Different scene, different renderer, so the two numbers aren't comparable. Today's figure is the one I'd trust for The Dream. The [daily story](/benchmaxxer-write-code-butcher-bay-linux-fps/2026-12-03/) carried the same 50 and the same caveat.

This is the Linux build heading for the handheld I wrote about in [Golfprompt and Butcher Bay Reach the Steam Deck](/golfprompt-butcher-bay-steam-deck-handheld-day/2026-12-01/). None of today's numbers come from a Steam Deck. Everything ran on my desktop with the RX 6600 XT and Mesa 26.2.2.

## Where this leaves the Linux build

The crashes are gone and so is the fake baseline, which leaves an honest number and an ugly one. The next job is the readbacks: 1.77 frames a second is not a game, and I want to know which draws are synchronising before I touch anything else. The first useful thing I can say about the picture is that it's there and it changes, which last week I couldn't.

The old GLES path is still behind a launch setting if I need to compare. I'm done measuring against a picture that never changed.

## Sources

Graphics specifications, both opened on 4 December 2026:

- [glPixelStore, OpenGL 4 reference pages (Khronos)](https://registry.khronos.org/OpenGL-Refpages/gl4/html/glPixelStore.xhtml), for how an unpack row length above zero changes how later texture uploads read client memory. Its initial value is 0.
- [NV_read_depth_stencil extension specification (Khronos registry)](https://registry.khronos.org/OpenGL/extensions/NV/NV_read_depth_stencil.txt), for why GLES can't read depth and stencil back without an extension. I didn't independently check radeonsi's extension list; that it's missing comes from my renderer's startup code and the commit notes.

Project evidence: the renderer commit, the present logs from the old GLES run, the crashing desktop GL runs, the final 170-second run, and gdb output from the diagnostic runs, all from my Linux desktop on 4 December 2026. The two standalone test programs ran again on the same driver and machine today. The Mac reference figure comes from the level sweep generated on 27 November 2026.
