---
project: Butcher Bay
title: The Mac Draws the Cell Block at Sixty
summary: The Mac conversion gained a level selector and optional ray-traced shadows, but a new light check exposed gaps in earlier coverage and performance claims.
format: longform
category: games
stats: Level selector = 39 packages | Corporate Office candidate lights = 0 to 5 | RT frame cost = unverified
---

I have been trying to make The Chronicles of Riddick: Escape from Butcher Bay run as an ordinary program on my Mac, at a full sixty frames a second. Tonight this Mac compiled its own copy and played the Universal logo at about fifty-nine frames a second. A few seconds later the program aborted. The prison cells are still unmeasured on this machine. On the MacBook Neo, running Omarchy, the menus already hold sixty and the cells do not.

The game is the 2004 Xbox title from Starbreeze and Tigon, published by Vivendi. I own a copy. The work is the same idea as the Dante and God of War III ports I wrote about yesterday: take the disc's own program, translate it ahead of time, and run that translation on the machine in front of me. Dante reached its first stretch of play on this Mac. God of War III drew a splash and then stopped. Butcher Bay's earlier numbers are from the Neo. Tonight is the first time this Mac drew the game.

## The menus already keep up

On 20 November 2026 the title screen and the main menu held about 60 frames a second on the Neo. A day earlier the same screens were about 15 to 19, and 7 to 9. I did not get that by making the processor draw the menus faster. The menus stopped asking it to draw. A graphics path now keeps the picture on the graphics chip, including depth and the stencil shadows, and the processor's share of menu drawing fell to nearly nothing.

An ordinary launch does not turn that path on. The measured runs set four switches:

```
RECOMP_NV2A_GL=1
RECOMP_NV2A_DEFER_COLOR=1
RECOMP_NV2A_DEFER_VISIBILITY=1
RECOMP_NV2A_FIXED_DEPTH=1
```

Those runs used an offscreen display driver. It still rendered on the Apple graphics chip in the Neo. The 19 November log from that machine named the chip as an Apple A18 Pro. I did not re-print the renderer string for the 20 November runs while writing this. None of these menu and cell numbers are from this Mac.

![The title card, logo over a dark prison exterior](linux-title-logo.png)

*The title card, written at 16:54 on 20 November 2026 by the Linux renderer. The logo is readable. A white shape sits on the right edge. This Mac has not shown this screen.*

![The main menu, New Game selected, prison gate at the right](linux-main-menu.png)

*The main menu from the same Linux run, also written at 16:54 on 20 November 2026. New Game is the selected row, and the corner says Not Signed In. The gate behind the menu is the same exterior as the title.*

## The picture is a prison, with streaks

I do not have a reference frame from a real Xbox to compare against, so I will not call any of this correct. What I can say is what the renderer actually wrote down.

Earlier the same day the guest picture was only half there. The left side was black. The right side was the prison gate in green light. That file is 320 by 240, which is the game's own picture buffer, not a photo of a window.

![Half a prison gate, the left side of the frame still black](linux-framebuffer-half.png)

*The game's own picture buffer at 15:41 on 20 November 2026, from the Linux run. The left half is black. The right half is the gate. This is the broken present, before the title card above.*

Gameplay, once I got into a cell block, is recognisable and wrong in a way I already knew about. Dark bands run across the frame. The colour leans magenta. A Help prompt sits in the corner. The handover notes say the streaks and the magenta cast predate the new graphics path. I looked at these files on the evening of 20 November before putting them here. I left out other captures that showed the rest of the desktop.

![A cell block with three figures, crossed by dark horizontal bands](linux-gameplay-streaks.png)

*A gameplay frame written at 17:36 on 20 November 2026 by the Linux profiling run. Three figures stand in a cell block, a Help prompt is in the corner, and dark bands cross the picture. This is the view that was still at a few frames a second.*

About one run in three still dies in a different way. A USB housekeeping loop never finishes. The pad goes dead, and if the game thread is the one stuck in the loop the picture freezes at zero. I have not caught it in a log yet. The notes say to retry.

## The cells are waiting on the processor

The menu fix did not move the cell block. Gameplay is typically 1 to 4 frames a second, depending on the view. It was about 1 before. A wall-clock sample of the graphics thread, saved with the 17:36 frames, split like this:

| Share | What it was doing |
|---|---|
| about 45% | Interpreting vertex programs on the processor |
| about 17% | Talking to the graphics driver |
| about 10% | Uploading textures |
| about 8% | Drawing, on the processor, the batches the graphics chip refused |

The game itself spends most of that time waiting. A gameplay frame runs about 200,000 vertex programs. That is the lighting, several times over, plus the shadow volumes. Sixty frames a second means those programs have to run on the graphics chip. Doing more of the same work on the processor will not get there.

The present rate is the number in the window title. A separate graphics counter stays on one flip and is not the frame rate. I am not going to quote it.

## This Mac drew the logo

This machine is a Mac with an M4 Max. I built the program here, on this machine, and left the older Linux binary where it was. The new one is a native arm64 program. A probe created an OpenGL context and named the chip as an Apple M4 Max. That probe is not a frame.

The boot is. The window opened, the game reached its entry point, and after a long stretch of loading at zero the logo sequence came up. The measured lines, from the window itself, were about 59 guest frames a second and 58 presented. One sample was 59.23 and 58.24. A few dipped to 50 and 51. I am not calling that sixty, and I am not calling it the prison. The file it opened during those seconds is the Universal logo video. The cells have not been timed on this Mac.

![The Universal logo, a globe and the word UNIVERSAL, with a black strip on the right](mac-universal-logo.jpg)

*The Universal logo, read back from this Mac's window at 20:14 on 20 November 2026. The picture is the game's own frame. The window was wider than that frame, so the right side is black. The title bar was reporting about 59 guest frames a second and 58 presented. The process aborted a few seconds later.*

The abort was the program itself. The crash report says abort, from the allocator, because a pointer being freed was never allocated. The stack is the window thread, inside the controller event code, while the logo was still on screen. It is not a guest fault. I have not fixed it. There was also one driver note before the logo, that a texture unit was bound as an integer sampler and the texture could not be used, so the driver substituted black. The logo still came out looking like the logo.

The window came out 3840 by 2300 in that capture. The settings file asks for 960 by 720. The size helper multiplies by the display scale on this Mac the same way it does on the Neo. The width matches that double scaling on a retina display. The height does not, and I have not chased it.

macOS still has OpenGL, and the newest core profile named in this Mac's header is 4.1. I checked that header on 20 November 2026. The Linux path uses later features this Mac does not have: a clip-control call, image load/store, and atomic counters. The Mac build avoids those. Geometry shaders do exist here.

The toolkit I am building on says, in the readme I opened, that a Mac build is in scope and that it uses SDL2 and OpenGL. The public page calls the current release v0.18.0. I have not diffed this tree against that tag. (On the afternoon of 21 November I did, and merged four of its fixes; that is the next section.) The vertex translator that ships with the toolkit targets a Windows shader language, and a few of its operations do not match the interpreter I already trust. I am not copying anyone else's translator. The one for this port has to be written from the interpreter that is already in the tree. The logo did not need it. The cells still do.

Two smaller things, so I do not pretend they are done. The comfort features from the Eternal Darkness port (a sharper internal picture, a pause menu, volumes, stick deadzone, and the rest) are not in this build. A full save-state of the kind that port uses is not portable either: that one snapshots an interpreter, and this game has already been translated into ordinary machine code. And the speed work is local. Nothing from it is committed.

## The next afternoon, the cell block

The abort from the night before did not come back. I launched it a dozen times today, windowed and headless, and none of them died. The fault was the controller code enumerating joysticks on two threads at once, and it was already fixed before I sat down; what I can say is that nothing I ran today reproduced it.

The black band is not a bug, and I spent a while proving that. Ever since the first Mac frame there has been a strip of black along the bottom, thirty-odd rows of it, and on the bad captures it looked like tiles dropping out. It is in the game's own art. Three things settled it.

I ran the same build through the processor's own rasteriser instead of the graphics chip, on the same menu screen. The band is identical in both. Those are two separate drawing paths over the same translated game, and they agree on the band while disagreeing on about twenty-six thousand pixels elsewhere in the panel.

Then I put this Mac's main menu beside the Linux one from last night, both resampled to the same size, and compared them a row at a time. They agree to within about one unit of brightness all the way down, including the falloff: 45.6 against 45.4, 43.5 against 43.0, 39.3 against 38.2, 14.9 against 14.9, and then zero in both. The Mac is drawing what the Linux build drew.

And in forty-one consecutive frames of the cell block, not one had a band of eight rows or more. The intermittent thirty-two-row case was from a binary an hour and a half older than this one, and it did not come back.

What misled me was my own measurement. I was counting near-black pixels in the bottom rows, which cannot tell a rendering fault from a dark floor, a letterboxed cutscene, or a menu that simply ends there. Four rounds of diagnostics went at a defect that was not there. I have replaced the measurement with a frame-by-frame capture that pairs each picture with the drawing call that produced it.

The cell block itself, on this machine, is at sixty. Over forty consecutive presented frames it ran 59.16 to 60.25. Two and a half million drawing batches went through, none of them refused, none of them falling back to the processor, and every vertex transformed on the graphics chip. A windowed run — a real window, not the offscreen driver — held 59.0 to 60.2 with no fault. I left it alone for two hundred seconds and it stayed up at 58.8 to 60.0.

Sound opened at 48 kHz and the audio processor started, and the first run I measured had no underruns in it. That measurement was taken while the level was loading and it was too kind. Playing it properly, the menu chatter came out as static and the log had 377 underruns in one windowed run. The queue was 43 milliseconds deep; the video path leaves the processor busy enough that it ran dry. At 85 milliseconds the same scene ran 4 underruns, and a fresh launch of the app has none so far. That is a deeper cushion, not a cure, and I have written it down that way.

![Riddick in a prison corridor with the Johns subtitle and a Help prompt](mac-gameplay-cellblock.png)

*The dream cell block on this Mac, read from the game's own framebuffer at 14:39 on 21 November 2026. Riddick stands in the corridor, the Johns subtitle is on screen, and the Butcher Bay sign is behind him. This is the picture at about sixty frames a second. Read from the framebuffer, not a photo of a window.*

I also merged four fixes from the toolkit's v0.18.0, which shipped on 20 November while I was writing the first draft. The three that matter are about two-dimensional quads: a pre-transformed vertex whose w comes out infinite is now drawn instead of being thrown away, fog at infinite distance follows what xemu does, and a colour clear now counts as drawing the surface. The fourth is the Mac's path folding, which was returning whatever spelling the game asked for while Linux returned what the disc holds. I applied them by hand because this tree's executor has diverged from the release by two thousand lines, and I left out the memory and audio-pacing work: bigger blast radius, and none of it was in the way.

The merge is not a guess. Refused batches are still zero, the frame rate is unchanged at 59.2 to 59.9, and the main menu moved slightly closer to the Linux reference. The menu did change by about nine thousand pixels, which is the fog fix landing on that tilted panel.

Ian played it before I finished this and found what my own numbers had missed. The window said fifty-five frames a second while the cutscenes crawled and the menus crackled, and both of those are true at once: the counter I had been trusting counts the display flipping, not the game drawing. A cutscene can flip sixty times a second over one frame of content.

Profiling that state found the real stall. Every video frame was being uploaded into a texture the graphics driver was still reading from the previous frame, so the driver waited for the chip (`GLDShareGroupRec::waitUsage`, 193 of 214 samples in the hottest path). The renderer now stages those uploads through three rotating textures, so the one being written is never the one in flight. Measured on the intro movie, distinct content frames went from 26 to 37 a second, and the wait disappears from the profile.

That is progress, not arrival: the present rate during the intro still swings between 26 and 59, and I have not re-measured the cutscenes since. What I will not do again is quote a flip rate as if it were the game's speed. So the sentence I would not write last night is now true: this Mac draws the game at sixty. What is still true is that I have run the opening block and one later stream, not a playthrough. The sign over the corridor, the subtitle box, the Help prompt — all of it is the game. Whether a crowded fight holds sixty I do not know yet, and I am not going to claim it.

## The picture moves onto Metal

Between the cell block and now I stopped translating the graphics into OpenGL and wrote a Metal renderer for the same translated game. The NV2A's vertex programs and register combiners are translated to Metal shaders; the draws, textures and depth go through that path. It runs at 4x MSAA with MetalFX spatial upscaling from 1920x1080 to 3840x2160, CAS sharpening at its 0.55 default, and an RGBA16Float offscreen target so the HDR path has somewhere to live. The OpenGL backend stays in the build as the A/B switch.

The measurement I care about is the boring one: a locked 60.00 frames a second at 4K on this Mac, an M4 Max, on a 16.7 ms frame. The 13-minute playtest logged 46,200 vblanks and 4,148,763 GPU draws, none declined and no late acknowledgements. I have not compared every room against an original Xbox and I am not going to call it identical. That was an earlier measured run, not a current performance guarantee; the November 28 capture runs later showed severe stalls.

![The facility gate at 4K through the Metal renderer](mac-4k-gate.jpg)

*The facility gate and Johns, read from the game's own framebuffer on this Mac (M4 Max), from the Metal work of 23 November 2026. 4x MSAA, MetalFX to 4K, CAS, ray-traced shadows. The Help prompt and the Johns subtitle are the game's own. What to notice: the barbed wire and the gate's lettering hold up at 4K, and the subtitle is legible.*

## Ray-traced shadows, with the cost still to measure

The shadows are a hybrid pass, not a replacement for the game's shadow volumes. Each frame takes about thirty opaque draws into a per-frame top-level acceleration structure built over a 256-entry cache of bottom-level structures, which hits in steady state. One shadow ray per half-resolution pixel at 960x540, a 3x3 depth-aware blur, and a composite that only touches pixels the light path says are lit, so the original stencil shadows are not darkened twice. Strength stays at 0.38.

I previously called the November 27 difference of 0.52 ms the GPU cost per frame. That was wrong. The script added averages for scene and presentation command buffers, which do not necessarily occur once per frame. Those numbers cannot establish the frame cost. The shadows remain optional, and I need a controlled measurement before I can say what they cost.

On November 27 the comparison script reported usable pairs for 33 packages and a visible difference in 21. I found a problem with that sweep the following day: it could accept a file-open message and select a frame from before the requested map became active. I am keeping the old report as a lead, not as proof of which levels have shadows.

![The same frame with ray-traced shadows bypassed, composited, and an 8x difference](mac-rt-ab.jpg)

*I1 Pigsville, one frame, 27 November 2026, drawn on this Mac (M4 Max): the ray-traced term bypassed on the left, composited in the middle, and the 8x amplified difference on the right. What to notice: the work lands on the door frame, the wall seams and the recessed panels. It is a contact term, not a new lighting model.*

## Every level behind one key

The level switcher is the change I use most. F2 opens a Native-4K list of all 39 shipped packages, grouped into four chapters: Single Max (11), Guard Quarters (3), Tower 17 and Mines (19), Facility and Finale (6). F3 and F4 step through levels, Shift steps chapters, Enter loads, Escape closes. The pad works too, and the menu holds the pad off the guest while it is open.

Underneath, it does not rewrite a controller binding. The host queues the engine's own `campaignmap "<package>"` command, executes it through `CStrF` and `ConExecute`, and follows the active package from the `Command_ChangeMap` hook rather than assuming the request took. The queue is drained from `CGameContextMod::Simulate` and from the per-frame pad poll, which is why a switch also lands while the game is paused. The disc files are untouched.

The test script does five things in one boot: F4 twice then F3, a warp from the pause menu, a menu selection, and direct warps into `Pa1_PrisonArea`, `I1_Abbott` and `Pa1_Infirmary`. The original test reported each server package opening and a lit frame, but its checks did not prove that each frame belonged to the requested map. I am not quoting a switch time because I have not measured one cleanly; the queue drains on the next frame, and the load is the load.

![The level select overlay listing all 39 packages](mac-level-select.jpg)

*The F2 level select on this Mac (M4 Max), 27 November 2026, read from the game's own framebuffer. Four chapter tabs, every package by title and id, Recreation Courtyard marked ACTIVE. What to notice: the row count, 17 of 39, and that the active level is shown rather than assumed.*

![Cryo Pyramids after a switch](mac-level-cryo.jpg)

*Cryo Pyramids, presented after a switch from the same boot, 27 November 2026. The New Mission panel and the Saving banner are the game's own. What to notice: the mission and saving panels; the older capture check did not independently prove map identity.*

## Thirty-three of thirty-nine

While the switcher was landing I ran a first coverage sweep. `tools/level_smoke.py` boots to the dream cell block, warps each shipped `*_Server.XDF` in turn, waits for a lit frame, and records the guest frame rate and a thumbnail.

The November 27 report marked 33 of the 39 packages as presenting at about 60. Four were marked black: `Pa2_Intro`, `Pa2_PrisonExit`, `Pa2_Rail`, `Pa3_Intro`. Two stalled the transition: `I1_Abbott` and `Pa1_Infirmary`. The report marked the two `*_Intro` packages, `Pa2_Rail` and `Pa2_PrisonExit` black, and the two stalled ones as having opened a package before presentation stopped. The later review found the capture checks were too weak to turn those labels into level-wide conclusions.

There is a wrinkle I am not going to smooth over: the switcher test opened Abbott and Infirmary and presented a lit frame, which the sweep says they do not. Either the two paths differ or the sweep's wait is too short. Until that is explained, those two stay on the list.

![A contact sheet of all 39 level packages, most marked OK at 60 fps](mac-coverage.jpg)

*The coverage sheet, generated on 27 November 2026 from this Mac's own frames: one frame per shipped package, green for rendered at about 60, red for black or stalled. What to notice: the six red entries, and that the sheet records 39 attempted packages; its labels still need stronger map-identity checks.*

## The next wall is the display

The sixty is the guest's vblank. I changed the emulated schedule to 120 as an experiment: the schedule does deliver 120 (600 vblanks in 5,000 ms), and the game produced 93 to 95 frames a second on this Mac with a Windows 11 virtual machine running at the same time. That is not 120, and I have not separated the engine's limit from the virtual machine's.

More important is a question I have not answered: whether the game steps by wall-clock time or by frame. If it is frame-stepped, doubling the vblank doubles the game's speed and the whole approach is wrong. The default is still 60. The experiment was later committed as an optional setting; speed correctness remains unverified.

## The missing lights show up in the counters

On November 28 I went back to the lighting. The detector had been reading one shader operand from the wrong bits and overlooking a valid way to name a constant. After I corrected it, a focused decoder test and the local Metal build passed. In a Corporate Office entry view the older diagnostic reported no extracted local lights. A separate run with the fix recorded five candidate lights and selected four for the shadow pass. That is an observation from one view, not proof that those positions or their shadows are right.

![Corporate Office comparison of the same frame with ray-traced shadows bypassed and composited](rt-corporate-20261128.jpg)

*Corporate Office on this Mac, captured at 2:03 p.m. Central on November 28, 2026. The left and middle panels are the same frame with the ray-traced term bypassed and composited; the right panel amplifies their difference eight times. The effect in this view is small.*

The same-frame difference there averaged 0.028 on an 8-bit RGB scale. In the Arrival entry sequence it averaged 0.431, and 3.4 percent of pixels changed by more than six levels in at least one channel. The title text in the frame belongs to the game. The comparison changes the shadow composite, not the camera.

![Arrival entry frame comparing ray-traced shadow composition on and off](rt-arrival-20261128.jpg)

*Arrival on this Mac, captured at 2:07 p.m. Central on November 28, 2026. The left panel bypasses the ray-traced term, the middle enables it, and the right shows the eight-times difference.*

![The Arrival entry frame split between shadow bypass and composition](rt-arrival-split-20261128.jpg)

*The same Arrival capture on November 28, 2026, split down the middle. Both halves receive the same display-gamma adjustment. The divider is an edit, not a change in the game.*

Final Battle recorded two candidate lights and two geometry instances in the sampled view, but the image pair showed no difference. Mine Rift, Tower 19 and Mine Exit were too dark to judge. I also changed the capture helper to wait for the requested active-map event before sampling. Even that event does not prove a level has finished loading.

## What I would tell you

The original 4K and 60 FPS numbers were real measurements of earlier builds. They do not establish today's performance. During the November 28 Arrival capture, the rate fell to 0–20 frames a second and audio underruns appeared while other work was running on the machine. I also changed how the geometry cache fingerprints its inputs. I have not separated the cost of that change from the concurrent load or capture overhead.

I have not completed a full playthrough, verified every level, checked the detected light positions against the game, or run a controlled performance comparison. The level selector and the new light counters make those questions easier to ask. They do not answer them for me.

## Sources

Toolkit. I read the [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) readme on 20 November 2026, through the quick start. It describes a static recompiler that turns an original Xbox program into C, with Linux and macOS named as hosts. On 21 November I read further: the [v0.18.0 release notes](https://github.com/sp00nznet/xboxrecomp/releases/tag/v0.18.0), the pushbuffer-executor and D3D-translation pages under `docs/technical/`, `docs/GETTING_STARTED.md`, and the nv2a and d3d module readmes. `GETTING_STARTED.md` is where the line about a Mac build being the least exercised comes from. The four fixes I merged are the ones the release notes describe; I read the diff between the v0.17.0 and v0.18.0 tarballs rather than trusting the prose.

The game. I read the [Wikipedia article](https://en.wikipedia.org/wiki/The_Chronicles_of_Riddick:_Escape_from_Butcher_Bay) the same evening for the credits and the date: Starbreeze and Tigon, Vivendi, Xbox in North America on 1 June 2004. I did not use it for any claim about this port.

On this Mac. The OpenGL 4.1 line is from this machine's SDK header (`kCGLOGLPVersion_GL4_Core`), not from a web page. I am not citing forum posts I only saw as search excerpts.

Earlier on this blog, from 19 November 2026: [Dante reaches play, God of War III hangs](/dante-recomp-host-plays-gow3-recomp-hangs/2026-11-19/), the short [GoW3 Recomp](/gow3-recomp/2026-11-19/) note, and the [Dante project entry](/dante-recomp-host/2026-11-19/).

The menu and cell rates in the table are from the project handover for 20 November 2026, measured on the Neo. I did not re-run them while writing this draft. The logo rates are from this Mac's window log the same night, the run that aborted at 20:14. The capture is a read of that window's picture, not a photo of the desktop.

The numbers in the new sections come from this repo's own records, not from memory: `README.md` for the Metal feature set and the hybrid RT pass, `Handover.md` for the 13-minute playtest and the 75 s verification, `pipeline/level-smoke.md` and `pipeline/level-smoke-logs/` for the coverage run, and `pipeline/rt-levels.md` for the per-level RT deltas. The 120 Hz paragraph is from experiment logs; the setting was later committed, but speed correctness remains unverified.

For the November 28 follow-up, I checked the [project comparison and build notes](https://github.com/itrimble/escape-from-butcher-bay#finding-the-missing-lights--november-28-2026) and the [light-decoder change](https://github.com/itrimble/escape-from-butcher-bay/commit/bfa1090). The images are from the same-frame diagnostic captures on this Mac; the light positions and overall performance remain unverified.
