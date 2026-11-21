# Architecture & Porting Research Reports

Technical audits and cross-platform porting blueprints for *The Chronicles of Riddick: Escape from Butcher Bay* (`xboxrecomp` static recompilation):

1. [`01-recomp-approach-audit.md`](01-recomp-approach-audit.md) — Pass 1 audit of the static recompilation approach, `perf-gp9` profiling bottlenecks, correctness gaps (culling, dependent texture stages), OHCI/APU runtime issues, and macOS readiness.
2. [`02-macos-port-and-peer-recomp-research.md`](02-macos-port-and-peer-recomp-research.md) — Pass 2 audit of the native macOS ARM64 CGL OpenGL 4.1 port, forensic root causes of the boot issues (`sdl2-compat` SIGABRT race, `ds_read_framebuffer == 0`, dead YUV/16-bit texture path, `3840x2300` HiDPI bug, `usampler2D` warning), and peer Xbox-to-Mac recomp research.
3. [`03-steam-deck-port-plan.md`](03-steam-deck-port-plan.md) — Steam Deck (`x86_64` SteamOS / Gamescope / RDNA 2 `RADV`) port blueprint covering x86-64 MMIO readiness, 15W APU busy-spin discipline, unified Vulkan across Mac/Neo/Deck, 3-tier `1280x800` 16:10 widescreen & UI/HUD resizing plan, Steam Input/PipeWire/Suspend-Resume, and Steam Linux Runtime 3.0 (`sniper`) packaging.
4. [`04-master-todo-and-roadmap.md`](04-master-todo-and-roadmap.md) — Approved takeover Master TODO and Option C Two-Stage Portable Path.
