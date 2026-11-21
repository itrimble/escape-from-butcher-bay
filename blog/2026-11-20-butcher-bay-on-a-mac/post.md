---
project: Butcher Bay
title: The Mac Played the Logo, Then Aborted
summary: This Mac played the Universal logo at about 59 frames a second, then the window code aborted. The Neo's menus still hold 60. The cells are unmeasured here.
format: longform
category: games
stats: This Mac, logo = about 59 guest and 58 presented | Then an abort in the window code | Neo menus = about 60 | Neo cells = 1 to 4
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

![The Universal logo, a globe and the word UNIVERSAL, with a black strip on the right](assets/mac-universal-logo.jpg)

*The Universal logo, read back from this Mac's window at 20:14 on 20 November 2026. The picture is the game's own frame. The window was wider than that frame, so the right side is black. The title bar was reporting about 59 guest frames a second and 58 presented. The process aborted a few seconds later.*

The abort was the program itself. The crash report says abort, from the allocator, because a pointer being freed was never allocated. The stack is the window thread, inside the controller event code, while the logo was still on screen. It is not a guest fault. I have not fixed it. There was also one driver note before the logo, that a texture unit was bound as an integer sampler and the texture could not be used, so the driver substituted black. The logo still came out looking like the logo.

The window came out 3840 by 2300 in that capture. The settings file asks for 960 by 720. The size helper multiplies by the display scale on this Mac the same way it does on the Neo. The width matches that double scaling on a retina display. The height does not, and I have not chased it.

macOS still has OpenGL, and the newest core profile named in this Mac's header is 4.1. I checked that header on 20 November 2026. The Linux path uses later features this Mac does not have: a clip-control call, image load/store, and atomic counters. The Mac build avoids those. Geometry shaders do exist here.

The toolkit I am building on says, in the readme I opened, that a Mac build is in scope and that it uses SDL2 and OpenGL. The public page calls the current release v0.18.0. I have not diffed this tree against that tag. The vertex translator that ships with the toolkit targets a Windows shader language, and a few of its operations do not match the interpreter I already trust. I am not copying anyone else's translator. The one for this port has to be written from the interpreter that is already in the tree. The logo did not need it. The cells still do.

Two smaller things, so I do not pretend they are done. The comfort features from the Eternal Darkness port (a sharper internal picture, a pause menu, volumes, stick deadzone, and the rest) are not in this build. A full save-state of the kind that port uses is not portable either: that one snapshots an interpreter, and this game has already been translated into ordinary machine code. And the speed work is local. Nothing from it is committed.

## What I would tell you

There is now a double-click app on this Mac, with its own icon, the same kind of launcher the Dante port uses. Opening it starts the game. The menus on the Neo are still the best evidence that a menu can hold sixty. Tonight this Mac joined them for one logo, at about 59, and then the window code aborted. The cells are a graphics-chip problem, and they have not been measured here. I will add the next frame when I have one, with the time and the rate, including a bad one.

## Sources

Toolkit. I read the [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) readme on 20 November 2026, through the quick start. It describes a static recompiler that turns an original Xbox program into C, with Linux and macOS named as hosts. I did not read the changelog or the per-module manuals.

The game. I read the [Wikipedia article](https://en.wikipedia.org/wiki/The_Chronicles_of_Riddick:_Escape_from_Butcher_Bay) the same evening for the credits and the date: Starbreeze and Tigon, Vivendi, Xbox in North America on 1 June 2004. I did not use it for any claim about this port.

On this Mac. The OpenGL 4.1 line is from this machine's SDK header (`kCGLOGLPVersion_GL4_Core`), not from a web page. I am not citing forum posts I only saw as search excerpts.

Earlier on this blog, from 19 November 2026: [Dante reaches play, God of War III hangs](/dante-recomp-host-plays-gow3-recomp-hangs/2026-11-19/), the short [GoW3 Recomp](/gow3-recomp/2026-11-19/) note, and the [Dante project entry](/dante-recomp-host/2026-11-19/).

The menu and cell rates in the table are from the project handover for 20 November 2026, measured on the Neo. I did not re-run them while writing this draft. The logo rates are from this Mac's window log the same night, the run that aborted at 20:14. The capture is a read of that window's picture, not a photo of the desktop.
