---
project: Escape from Butcher Bay
title: Butcher Bay Was Fine; My Debug Warp Was the Bug
summary: The level I spent days debugging loads at 60 frames a second through the game's own checkpoint menu, while the new Linux build runs on a Steam Deck at 1 to 3.
format: longform
category: games
stats: I1 checkpoint = 60 fps | Batch captures = 28 of 38 | Clean after retest = 32 | Deck intro = 1 to 3 fps
---

For three days I chased a freeze in my Mac conversion of Escape from Butcher Bay. The level I was testing would load, stop drawing, and sit at zero frames a second. The level was fine. The game's own checkpoint menu loads the same save at 60 frames a second. My test shortcut was the broken part.

The shortcut is a debug warp I built to jump between levels. It asks the engine to change maps in the middle of a session, which is not how the retail game moves from one level to the next. I had been treating that shortcut as the game. When it failed, I went looking for a bug in the level, the renderer and the save. The save was valid. The renderer was drawing. The level had been ready the whole time.

## The freeze was in my shortcut

The level was Abbott, the first real level after the tutorial. On a fresh boot the warp reached the level, reported that the scene was ready, then drained to zero frames a second. I spent most of a day instrumenting the frame handoff: the slot table, the callback that retires a presented frame, the producer that builds the present command. The producer completed its work. The callbacks stopped one slot behind it. Every probe pointed at the next layer down, and none of it changed the result.

The mistake was the test path. The retail game has a Checkpoints menu. It lists the saves on the console, and loading one goes through the same path a player uses. I put the Mac save directory in place, opened the menu, chose the Abbott save, and the level came up. The scene stamp read `level=I1_Abbott`, `load_refcount=0`, and the presenter held between 59.94 and 60.94 frames a second. The frame was a first-person view of a door and the game's HUD, not a menu or a loading screen.

![The Checkpoints menu listing Checkpoint, 13.Abbott and 01.Escape](butcher-bay-checkpoints-menu.jpg)

*The retail Checkpoints menu in the Mac build on 1 December 2026. The Abbott save is the second entry. This is the path that loads the level cleanly.*

![A first-person view of a metal door in the Abbott level](butcher-bay-checkpoint-i1.jpg)

*Abbott after loading 13.Abbott through the Checkpoints menu on 1 December 2026. The level is playable and the counter held near 60 frames a second; the save was never the problem.*

One detail matters for the test tooling. A checkpoint load does not produce the scene-ready line the warp path produces. The `ready` flag stays at zero even while the level is playable. The check has to use the level name and a load count of zero instead. The [30 November entry](/escape-from-butcher-bay/2026-11-30/) added the scene stamp that made this visible. Without it I would have called the checkpoint load a failure too.

## What the level sweep actually found

The level sweep is a separate instrument. It boots the game, requests a package, waits for the level to report ready, and captures the frame. The first batch covered 38 package entries and captured 28. Ten did not pass.

I reran those ten one at a time. Four were artifacts of running four levels in one process: `Pa1_Arrival`, `Pa2_Diner`, `Pa2_Intro` and `Pa2_WorkPass` all captured cleanly on their own boot. That brings the clean count to 32.

Six remained, and they are not all the same failure:

| Result | Packages |
|---|---|
| Low frame rate | `I1_Pigsville` (2 to 3), `Pa2_Lair` (0 to 2), `Pa2_M_Entrance` (3) |
| Presented, but the camera found no settled frame | `Pa2_PrisonExit` (58.6), `Pa1_Intro` (49.7) |
| Never reported ready | `Pa3_Intro` |

The two in the middle are healthy presenters that my capture rule rejected because the scene never stopped moving long enough. The three low-frame levels are real stalls. `Pa3_Intro` is a warp that never finished, and I have not separated a bad package from a bad request. Abbott is the level I proved separately through the checkpoint menu.

![A contact sheet of six captured levels: Prison Area, Aquila, Courtyard, Hangar, Corporate Office and Cryo Pyramids](butcher-bay-level-sweep.jpg)

*A contact sheet from the first sweep on 1 December 2026: six of the levels that did capture. The sheet is a record of frames, not proof that every transition completed.*

That is the honest shape of the coverage: 32 clean captures, two levels that drew but did not settle, three real low-frame stalls, one request that never reported ready, and Abbott proven by a different route. The 39-package selector is still not a verified 39-level playthrough.

## The Steam Deck build runs, slowly

The Deck work started with a build problem. The Deck has no compiler or CMake, and its system partition needs a password I did not have, so I built the Linux x86-64 binary in a Fedora 42 container on the Mac. The binary needs GLIBC 2.38; the Deck has 2.43, and every shared library it asks for is present.

The first build compiled everything except the renderer. The Linux renderer called a few diagnostic helpers that lived inside an Apple-only block, which GCC rejected. Moving those helpers out was a small fix. The next run had a bigger one: the game had silently fallen back to the SDL software framebuffer because the OpenGL backend was still behind an opt-in environment variable on Linux. Metal does not exist on the Deck, so OpenGL is the renderer now, not a fallback.

Audio was the next wall. The AC'97 bus-master trap took the Windows exception path on x86-64 Linux, where the handler registration is a stub that returns nothing. The page stayed writable, the guest waited for a channel reset that never completed, and the boot stopped. The arm64 path already had the working version: mark the page read-only, catch the fault, emulate the store. I pointed x86-64 Linux at the same path. The trap now arms, and the guest gets past DirectSound init.

The Deck reports the renderer as `AMD Custom GPU 0405 (radeonsi, vangogh, ACO)`, so this is the real GPU, not a software rasteriser. It draws the intro and menus. It does not hold 60. The measured range is 1 to 3 frames a second at a 1280 by 720 window, and I have not loaded a checkpoint on the Deck yet to see whether gameplay is better than the intro.

The logs point at the ordered depth-and-stencil path, which falls back to an image path with a memory barrier around overlapping triangles. I have not timed each call, so I am not calling that the cause yet. What I can say is that the Deck build runs, the controller is detected as a Steam Deck Controller, and it is not playable at this frame rate.

## The 32-stack number came back

On 28 November I wrote that 32 guest thread stacks made a level load freeze, and I went back to 8. The normal boot was creating ten workers, so 8 was already too few and the ninth ran inline. I raised the cap to 32 again after the pool-full handle fix, and one level switch held 60.0 frames a second. I have not repeated the full sweep, so the old 32-stack freeze is not disproved. It is a live risk, and I will report it either way.

The [28 November entry](/escape-from-butcher-bay/2026-11-28/) has that history. The [29 November correction](/escape-from-butcher-bay/2026-11-29/) still stands as well: the ray-traced shadow cost is withdrawn, and nothing in this work puts a number back on it.

## What I would tell you

Test the path a player uses. I built a shortcut, trusted it, and spent days debugging the game through it. The retail checkpoint menu took a minute to try and answered the question the shortcut could not.

Instrument the instrument. The scene stamp caught a false pass on 30 November, and the checkpoint load then showed that my readiness check was looking for the wrong signal. A number from a test tool is only as good as the thing it measures.

A build that runs is not a port. The Deck build starts, renders, and recognizes the pad. At 1 to 3 frames a second it is a milestone, not a product. The next step is to load a save on the Deck and measure gameplay before touching the renderer again.

## Sources

- [Steam Deck tech specs](https://www.steamdeck.com/en/tech): Valve's page, opened 1 December 2026. It gives the 1280 by 800 display, the 4 to 15 watt APU and the Arch-based SteamOS. It does not say anything about this port.
- [xboxrecomp](https://github.com/sp00nznet/xboxrecomp): the static recompilation toolkit, opened 1 December 2026, including its README. It documents the Linux and macOS OpenGL path and the library-only build. It does not verify this game's rendering or performance.

The frame counts, stamps and timings are from my own runs on 1 December 2026, recorded in the project's pipeline logs and the Deck's own output. The 32-stack sweep and the Deck checkpoint test are the two things I have not finished.
