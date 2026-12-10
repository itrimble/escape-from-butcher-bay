# X drafts: Escape from Butcher Bay

Drafts and the publication log. Publishing goes through the product-diary X pipeline after review.

## 2026-12-04: Linux crash fixed, 60 fps baseline was a stale frame

Status: draft, pending review (not queued)
Blog draft: `content/blog/2026-12-04-escape-from-butcher-bay/post.md` (blog-check PASS)
Live link: none yet; add the blog URL to the reply only after the post is merged and deployed.
Media:
- `content/x/media/2026-12-04/butcher-bay-flips-vs-new-frames-x-landscape.mp4` (1920x1080, 7 s, Remotion chart, no audio) with poster `content/blog/2026-12-04-escape-from-butcher-bay/assets/butcher-bay-flips-vs-new-frames-20261204-poster.png`
- `content/blog/2026-12-04-escape-from-butcher-bay/assets/butcher-bay-dream-inlevel-frame-85s-20261204.png` (the level actually drawing: gantry, Help prompt, 1223x917 crop)
- `content/blog/2026-12-04-escape-from-butcher-bay/assets/butcher-bay-gles-stale-frame-20261204.png` (the one-colour frame that was flipping 60 times a second)

Post 1:
My Xbox recompilation of Escape from Butcher Bay flipped 60 frames a second in its first level on Linux. The log said zero new frames: ninety seconds of the same brown picture, flipped over and over.

Post 2:
The fix meant chasing two crashes in my own renderer, not a driver bug: a 1,228,800-byte write into a 926,720-byte buffer, and a leftover OpenGL row-length setting that made the driver read past a tight 640x480 upload. Reproduced both without the game.

Post 3:
The level draws now. Screenshots at 65 and 85 seconds show the same gantry and a Help prompt, plus one new button icon. It renders at 1.50 to 1.55 new frames a second, and I'll take slow and real over fake and smooth.

Reply (after deploy):
Write-up with the logs, the chart and a correction to yesterday's 50 fps figure: <blog URL once live>

Fact check: numbers from the game's present log, the renderer commit and the final 170-second run on 4 Dec 2026, RX 6600 XT, Mesa 26.2.2. No Steam Deck run. The 59.94 Mac figure is a present rate from the 27 Nov level sweep, not a content-change count.

## 2026-12-05: strict Hor+ 16:10, no stretched HUD

Status: posted 2026-12-05; root https://x.com/itrimble/status/2129424622277808549
Blog: https://blog.remnantsecurity.com/wider-cell-block/2026-12-05/ (live)
Draft: `content/blog/2026-12-05-wider-cell-block/wider-cell-block.md` (blog-check PASS; the post also covers the shoulder camera, the Omarchy profile and the release pipeline).
Media:
- `content/x/media/2026-12-05/remotion/wider-cell-block-x-landscape.mp4` (1920x1080, 8 s, Remotion BeforeAfter, edited comparison, no audio) with poster `content/x/media/2026-12-05/remotion/wider-cell-block-x-landscape-poster.png`
- `content/blog/2026-12-05-wider-cell-block/assets/wider-cell-block-blog-square.mp4` (1080x1080 blog cut)

Post 1:
Butcher Bay's 4:3 box wasn't the window. The game asked for a 4:3 camera, and the interface shared the same aspect value. Raising the aspect alone stretched the HUD with the world.

Post 2:
The fix keeps the vertical framing: set the 16:10 aspect on the last viewport record, solve the FOV from the tangents, then scale the 2D layer by (4/3)/aspect. Central 4:3 differs 5.58%; side bands 82.7/69.7%; HUD bbox unchanged; 60.44 fps.

Post 3:
A wider camera is only half the fix; the interface needs its own projection or it stretches with the world.

Reply (posted):
Full breakdown, the profile and the measurements: https://blog.remnantsecurity.com/wider-cell-block/2026-12-05/

Fact check: before/after frames from one boot at Pa1_TheDream, 5 Dec 2026, Mac Metal build; HUD bbox x 107..156 and y0 345 in both; 60.44 fps after the flip. The Linux profile is separate: Pa1_TheDream at 6.0 fps, 20 s per-thread sample, RX 6600 XT, Mesa 26.2.2. The 4:3 interface correction is Metal-only today. No long hand-played session and no second Mac.

## 2026-12-09: four levels on Linux, and a ready flag I didn't trust

Status: queued pending (added with --skip-url-check because the post is not live); one gated publish attempt on 9 Dec was held at Gate 4 (blog URL 404)
Blog: https://blog.remnantsecurity.com/butcher-bay-linux-four-levels-level-select/2026-12-09/ (not live yet; publish the longform as `posts/2026-12-09/butcher-bay-linux-four-levels-level-select.md` so this route exists)
Draft: `content/blog/2026-12-09-escape-from-butcher-bay/post.md` (blog-check PASS); X JSON `content/x/2026-12-09-escape-from-butcher-bay.json`
Media: the four cropped Linux frames (tutorial look-right, Hangar, Cryo Pyramids, Abbott) on post 1; the 8 Dec Mac Hangar frame on post 2.

Post 1:
My Linux port of Escape from Butcher Bay said "scene ready" two frames after each level jump this morning.

Two frames is too fast to believe, so every jump also saved a picture. Four jumps, four real places in the game: the tutorial, a hangar, the cryo pods and an apartment.

Post 2:
The pictures caught what the flag couldn't. The hangar door on Linux has a dark rectangle over it that my Mac build doesn't draw, and every frame sits flush left in the window with a black band down the right side.

Post 3:
New frames per second after each jump: 20.95 to 32.00 at the first sample, 45 to 60 by the last. Two-second samples, no mods, nobody playing. Not a benchmark.

Don't trust a ready flag on its own; save a frame from every level you claim to have reached.

Reply (after deploy):
The full run, the frame rates and what's still broken: https://blog.remnantsecurity.com/butcher-bay-linux-four-levels-level-select/2026-12-09/

Fact check: four runs on the Linux lab box (Radeon 8060S, Omarchy), 9:42 to 9:45 am on 9 Dec 2026, empty mods folder, run logs and outcome files read over SSH. Mac Hangar frame from the 8 Dec Metal sweep on the M4 Max. The binary used isn't named in the logs, so the runs aren't tied to the merged catalog split.
