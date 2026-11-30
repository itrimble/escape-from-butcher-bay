---
project: Escape from Butcher Bay
title: Butcher Bay Spots More Candidate Lights on Mac
summary: A lighting fix finds more candidate lights in the Mac game, while new captures expose gaps in the level and performance checks.
format: longform
category: games
stats: Corporate Office candidate lights = 0 to 5 | Arrival changed pixels = 3.4% | Full-level coverage = unverified
---

The Mac version of Escape from Butcher Bay can now identify more candidate lights when it draws extra shadows. That gives me a better view of what the effect is doing in later rooms. It also exposed a problem with the way I had been counting successful level captures. I would rather correct the count than put a nice number over the wrong picture.

## Butcher Bay finds its missing lights

The optional shadows sit on top of the game's original lighting. The renderer gathers scene geometry, traces a shadow mask and blends it into the image. The game passes light positions through small vertex programs. My detector misread one source selector and failed to recognise another valid selector, so some of those positions never reached the shadow pass.

I corrected the decoding and ran a focused test as well as a local Metal build. In a Corporate Office entry view, the earlier run reported zero extracted local lights. A separate run with the fix recorded five candidate lights and selected four. That tells me the detector is seeing more candidates. It does not prove the positions are right or that every room gets the right shadow.

![Corporate Office comparing one frame with ray-traced shadows bypassed and composited](rt-corporate-20261128.jpg)

*Corporate Office on this Mac at 2:03 p.m. Central on November 28, 2026. The first two panels are the same frame with the shadow term bypassed and composited. The third amplifies the difference eight times.*

The difference in that frame is subtle: the mean change is 0.028 on an 8-bit RGB scale. The visibility mask is below half visibility over 0.20 percent of its pixels. Neither number is a judgement about how the whole level looks.

## Arrival gets a same-frame comparison

I also captured the Arrival entry sequence with the effect bypassed and enabled on the same presented frame. The mean difference was 0.431 on the same scale; 3.4 percent of pixels changed by more than six levels in at least one channel. The third panel below amplifies the difference. It is a way to see the contribution, not a claim that every dark edge is a correct shadow.

![Arrival entry sequence comparing the same frame with ray-traced shadows off and on](rt-arrival-20261128.jpg)

*Arrival on this Mac at 2:07 p.m. Central on November 28, 2026. Left is the shadow term bypassed, middle is composited, and right is the eight-times difference. The title overlay is in the captured frame.*

![Arrival frame split between ray-traced shadow bypass and composition](rt-arrival-split-20261128.jpg)

*The same Arrival capture on November 28, 2026, split down the middle. The divider is an edit and both sides receive the same display-gamma adjustment.*

The [project page](https://github.com/itrimble/escape-from-butcher-bay#finding-the-missing-lights--november-28-2026) also has an animated wipe and an MP4 made from this still. The moving divider is mine; it is not gameplay footage. The [previous diary entry](/escape-from-butcher-bay/2026-11-25/) described the first dynamic-light pass. I cannot yet support its broad wording that lights cast shadows from their correct positions throughout the game.

## The level count needs another pass

The November 27 sweep reported usable pairs for 33 packages, with a visible difference in 21. I found that it could accept a package-open message and choose frames captured before the requested map became active. I am treating those figures as leads, not level coverage. The updated capture tool waits for the active-map event and flags dark views, though that event does not prove the level finished loading either.

In one Final Battle entry view I saw two candidate lights and two geometry instances, but no difference in the selected pair. Mine Rift, Tower 19 and Mine Exit produced views too dark to judge. I have not completed a campaign playthrough or checked the detected positions against a reference.

## The frame rate needs a clean test

The earlier 4K numbers described earlier builds. During the November 28 Arrival capture the game fell to 0–20 frames a second and reported audio underruns while other work was running on the Mac. I also changed the geometry cache to fingerprint the positions and indices it actually uses. I have not isolated the cost of that change from the other load or the capture overhead.

The fix gives me a better instrument for the next pass. It does not give me a new performance claim. I need a controlled comparison and more than an entry frame before I call the remaining levels checked.

## Sources

- I opened the [project's current comparison notes](https://github.com/itrimble/escape-from-butcher-bay#finding-the-missing-lights--november-28-2026) and [light-detector change](https://github.com/itrimble/escape-from-butcher-bay/commit/bfa1090) on November 28, 2026. The images and counters are from the local diagnostic runs described above; the light positions and current performance remain unverified.
- I opened the [xboxrecomp project](https://github.com/sp00nznet/xboxrecomp) on November 28, 2026 for the original Xbox recompilation toolkit. Its documentation does not establish the correctness of this port's rendering.
