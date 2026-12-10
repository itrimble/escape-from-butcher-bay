---
project: Escape from Butcher Bay
title: Butcher Bay on Linux Reaches Four Levels by Level Select
summary: My Linux build of Escape from Butcher Bay jumped from its opening into three later levels and turned the camera in the first one, with no mods loaded, though the picture still sits off to one side.
format: longform
category: games
stats: Levels reached = 4 of 39 | Mods loaded = 0 | First in-level new-frame rate = 20.95 to 32.00 fps | Runs = 4, about a minute each
---

My Linux port of Escape from Butcher Bay visited four of its levels this morning on one of my two lab boxes. It booted, sat through its opening, then used the game's own level select to jump into three later levels: a hangar, a room full of cryo pods and an apartment. In the first level the camera turned when a script pushed the stick. Nobody played it by hand, the picture sits in the left two-thirds of the window, and one door has a dark patch the Mac version doesn't, but these are real frames from four different places in the game.

## What merged, and what actually ran

The mod loader split I described [last night](/escape-from-butcher-bay/2026-12-08/) merged into main at 9:41 this morning as [pull request 10](https://github.com/itrimble/escape-from-butcher-bay/pull/10). Load order, the folder of mods and conflict handling now live in their own catalog module, and the old overlay file keeps only path lookup. The commit note says the linked binary visited the tutorial twice on the same box with the catalog loaded. I didn't see those runs; I'm taking the note at its word.

The four runs this post is about came a minute or two after that merge, between 9:42 and 9:45, and they aren't a test of the catalog. Each one pointed the loader at an empty folder, and every log opens with `loaded 0 mods, 0 files (0 conflicts)`. My session notes said "camera mods off". It was really no mods at all. The log also doesn't name the binary, and the newest build on that box dates from 7:23 pm on 8 December, so I can't prove these runs used the merged code. What they do show is the stock game, with no zoom lens and no [widescreen patch](/wider-cell-block/2026-12-05/), drawing four levels on Linux.

The box is a Ryzen AI Max+ 395 machine running Omarchy, and the renderer reports `AMD Radeon 8060S Graphics (radeonsi, strix_halo, ACO)`. The window is 936 by 490 points at a scale of two, so every capture is 1872 by 980 pixels.

## A delayed warp and one push of the stick

Each run used the same recipe. The game boots and plays its opening, and roughly 40 seconds in, by the flip count, a harness drops a level name into a hotkey file. The port's level switcher, which knows 39 levels across 4 chapters, turns that into the game's own console command, `campaignmap`, and logs a map request. Two frames later it logs `scene ready`. Two frames is fast enough that I don't trust the signal on its own; the stills below are what convinced me each warp landed somewhere new.

![The Butcher Bay tutorial bridge with three prisoners and a guard, a Help prompt at upper right, and a wide black band filling the right side of the window](butcher-bay-dream-gate-full-window-20261209.png)

*The full 1872 by 980 window on the Linux lab box, 9 December 2026 at 9:43 am, just after the warp into the tutorial. The game draws into the left 1306 columns and the rest is black.*

That band comes from the port's own frame dump, not from my cropping, though nobody was looking at the monitor to confirm the window shows the same thing. A 980-pixel-tall 4:3 picture is 1306 pixels wide, and the dump has it flush left in the wider window, undistorted, with nothing in the other 566 columns. I've cropped the band out of the remaining frames so the game itself is readable.

The first run also tried input. About 45 seconds in, the pad script held the right stick to the right for 700 milliseconds. The pad log line for that step prints `digital 0x00 analog 0x00`, which doesn't show stick values at all, so the log isn't the evidence. The frames are. The before and after captures have different checksums, and the camera clearly swung off the bridge.

![The tutorial bridge after the camera turned right, showing a concrete deck in brown fog and a Help prompt with a red B button icon](butcher-bay-dream-look-right-help-prompt-20261209.png)

*The same run after the stick push, 9 December 2026 at 9:43 am, cropped to the game's 1306 by 980 picture. The camera has turned off the bridge to the deck, and the Help prompt now shows its B button icon.*

The Help prompt is a small detail I like. In the first frame it's just the word; after the turn it carries the red B icon the game uses for that button. I can't say yet whether the icon was late to load or is tied to where the camera points.

## Hangar, Cryo Pyramids and Abbott

The other three runs had no pad input. They warped and captured whatever the camera was looking at.

![A Butcher Bay corridor ending in a heavy yellow and grey door with a flat dark rectangle over its center and the word Saving at upper right](butcher-bay-hangar-door-dark-panel-20261209.png)

*The Hangar run, 9 December 2026 at 9:43 am, cropped. A flat dark rectangle sits over the middle of the door, and the game's Saving indicator is up.*

The Hangar frame is the one with a visible problem. Something rectangular and nearly black covers the center of the door, with the round lock mechanism drawn on top of it. The Saving indicator at top right is the game's own autosave firing on arrival, and that part is fine. The rectangle isn't, as far as I can tell: the same door in last night's Mac sweep has no dark panel at all.

![The same Butcher Bay hangar door rendered on the Mac, with the yellow and grey panels intact and no dark rectangle over the center](butcher-bay-hangar-door-mac-metal-20261208.jpg)

*The Hangar after the warp in the Mac sweep, captured 8 December 2026 at 6:21 pm on an M4 Max with the Metal renderer and a widescreen picture. The center of the door draws normally.*

The two runs differ in more than the renderer, though. The Mac sweep loaded the widescreen plugin, and this morning's run loaded nothing, so I can't yet pin the dark panel on the Linux renderer alone. The Mac frame has its own oddity, a repeated strip of wall at both edges that I'd guess comes from widening the picture. I haven't checked either against the original Xbox game.

![A row of grey cryo pods with glowing blue windows in the Cryo Pyramids level of Butcher Bay](butcher-bay-cryo-pyramids-pods-20261209.png)

*The Cryo Pyramids run, 9 December 2026 at 9:44 am, cropped. The pods' blue windows and panel detail drew cleanly.*

![A dark metal door with diagonal panel detail and a green light above it in Abbott's apartment](butcher-bay-abbott-apartment-door-20261209.png)

*The Abbott's Apartment run, 9 December 2026 at 9:45 am, cropped. The camera spawned facing a door.*

Neither of those two shows anything obviously broken, though a camera pointed at a wall isn't a hard test.

## The frame rates, read carefully

The port logs two numbers every couple of seconds: how often the screen flips, and how often a flip carries a newly drawn frame. I learned on [4 December](/butcher-bay-linux-crash-fixed-fake-60-fps/2026-12-04/) that the first number can sit at 60 while the game draws nothing, so the second is the one I trust. Each run's outcome file says `READY` followed by the first new-frame sample after the warp. Here's that sample and the last one in each log:

| Level | First sample after warp | Last sample in log |
|---|---|---|
| The Dream (tutorial) | 20.95 fps | 60.04 fps |
| Hangar | 28.44 fps | 46.47 fps |
| Cryo Pyramids | 32.00 fps | 45.47 fps |
| Abbott's Apartment | 30.99 fps | 60.01 fps |

Those come from one to three samples per level after the warp, each covering roughly two seconds, so they aren't benchmarks. They're better than the under-two-frames figure from 4 December, but that was a different machine, a different renderer path and the tutorial level only, so I'm not putting the two side by side. Before the warp, during the opening, all four runs mostly sat between 25 and 27 new frames a second, with dips to about 16.

## How this compares with the Mac sweep

None of these levels is new to the port. Last night's coverage report merged a sweep of all 39 level packages on my M4 Max Mac, running the Metal renderer, and 35 of them rendered there, Hangar and Cryo Pyramids among them. Abbott's Apartment was one of the two that stalled: its log shows the new-frame rate falling to 0.17 and then 0.00 after the scene-ready line, and it never recovered. This morning on Linux, Abbott kept drawing, and its last sample was 60.01. That's one short run on a different machine with a different renderer, so I'm not calling the Mac stall fixed. It does make Abbott the first level I'd rerun on the Mac.

## Where this leaves the port

Four levels out of 39 on Linux is a sliver. The warp-and-capture loop takes about a minute a level, though, so running the other 35 on Linux is a script away. The next things to fix are on screen: the picture needs to sit in the middle of the window, and that Hangar door needs a proper look against the original. After that comes a run with the mods folder full again, so the catalog that merged this morning gets tested on the levels it's meant to serve.

## Sources

Project pages, opened on 9 December 2026:

- [Pull request 10, mod catalog split (GitHub)](https://github.com/itrimble/escape-from-butcher-bay/pull/10), for the merge time and the commit note describing the earlier tutorial visits with the catalog loaded. I didn't rerun or watch those visits.
- [The merge commit for the catalog split (GitHub)](https://github.com/itrimble/escape-from-butcher-bay/commit/fdc846b), for the file list (the new catalog module is 415 lines, and the overlay file shrank by roughly 350 lines) and the test results in its note, which I read but didn't rerun.

The Mac comparison comes from the coverage report and Hangar log written by last night's sweep, read on my Mac on 9 December.

Run evidence: four run logs, the outcome files and the captured frames from the lab box, all written between 9:42 and 9:45 am on 9 December 2026 and read over SSH the same morning. The frame checksums on the box match the copies on my Mac.
