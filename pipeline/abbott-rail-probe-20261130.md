# Abbott probe, Rail A/B, and batch logs

Captured 2026-11-30. This file quotes the log lines that decide the three questions. The full run logs are copied next to it under `pipeline/abbott-rail-probe-20261130/logs/`. The 26-level batch was still on boot 4 when this file was written. Boots 1–3 are complete copies. Boot 4 and later are not in the copy yet.

`game_files` was hashed before any of these boots. `default.xbe` was `9f95842295e5a7706ff1a51eaed6aa9b579c90e48844cf08f690d3fb49b3c3ce`. `Config_Xbox_1.mpp` was `a845894fc299130a31b2d4e6201306a8c7ca78b30a395783f30c0627b7b2e6cd`. The after-batch compare had not been run when this file was written.

## I1_Abbott: edx is 0 at the stall

Boot `/tmp/efbb-abbott-probe-20261130-194800`, binary `build/EscapeFromButcherBay`, `RECOMP_WARP_PROBE=1`. Warp command was `campaignmap` with `cg_clearmenus; pause 0`. Scene ready was req 3, frame 1742. Hit 12929 at `0x003073A3` is the call that matches the old failure: `ebx=0x8232E534`, `edx=0`, `[edx+0xC]=0xBEEF0001`. The next line skips that target and returns to `0x003073A6`. Presentation then stays at 0.00 fps.

Hits 1–12928 at the same site used `edx=0x00510C50` and target `0x00249390`. Those 12,928 lines are in `logs/abbott-probes.txt` and are not repeated here.

```
15322:  [WARP] queued -> I1_Abbott (Abbott's Apartment) [deferredscript "cg_clearmenus; pause 0; campaignmap \"I1_Abbott\""]
18666:  [WARP] scene ready -> I1_Abbott (req 3) frame 1742
```

Stall, from `logs/abbott-run.log`:

```
[PROBE] pc=0x003073A3 ebx=0x82318C58 edx=0x00510C50 edx_is_zero=0 [edx+0xC]=0x00249390 hit=12926
[PROBE] pc=0x003073A3 ebx=0x82318EB0 edx=0x00510C50 edx_is_zero=0 [edx+0xC]=0x00249390 hit=12927
[PROBE] pc=0x003073A3 ebx=0x82318F48 edx=0x00510C50 edx_is_zero=0 [edx+0xC]=0x00249390 hit=12928
[PROBE] pc=0x003073A3 ebx=0x8232E534 edx=0x00000000 edx_is_zero=1 [edx+0xC]=0xBEEF0001 hit=12929
[ICALL] target 0xBEEF0001 is not code -- skipped 1 time(s) (null or wild function pointer, at call #106081946)
  [ICALL] caller_ret=0x003073A6 esp=0x00F7D0D0 ecx=0x8232E534 eax=0x00000000 recent: 003067F0 00306810 003067F0 00249360 00249380 FE000000 FE000004 BEEF0001
  [ICALL] [ecx]=00000000 00000000 00000000 00000000
```

Presented fps after that scene-ready line:

```
19778:  [FBWIN] presented 23.98 fps, guest 22.98 fps, fresh 22.98 fps
19787:  [FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps
19788:  [FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps
19797:  [FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps
19798:  [FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps
19807:  [FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps
19808:  [FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps
19817:  [FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps
```

The `[ICALL] [ecx]` dump in that block is the low-RAM alias. The contiguous-window read is the next section.

## Contiguous object 0x8232E534

Dumped on the first visit to `0x003073A3` during this load, before the bad object was reached. 128 bytes, 32 of 32 dwords zero. At the stall, `edx = MEM32(ebx) = 0`, so the vtable dword was still zero.

```
[PROBE] contig 0x8232E534 128 bytes, zero_dwords=32/32
[PROBE]  +00 00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000
[PROBE]  +20 00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000
[PROBE]  +40 00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000
[PROBE]  +60 00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000
```

## esi around 0x002F3B4D

Every `esi` probe from the boot. The `0xBEEF0001` store is the last call, during startup file-cache, before the Abbott warp. `[ebp+8]` is `0x74274DD0`. Entry `esi` is `0x74274DD8`, which is that object plus 8. It is still `0x74274DD8` immediately before `sub_0002C770`, with `eax=0x0000A000`. After that call, `esi` is 0 and `eax` is `0xBEEF0001`. Caller-post still has `esi` 0.

`sub_0002C770` assigns `esi = eax` after the thread-create return, then pops `esi` in the epilogue. The value observed on return is 0, so that pop did not restore `0x74274DD8`. The instruction that zeroed the saved slot was not identified.

Earlier calls through the same function kept `esi` and returned handles such as `0x48000003`.

```
522:[PROBE] pc=0x002F3AC0 entry esi=0x74044944 [ebp+8]=0x00000000 extra=0x74044944
523:[PROBE] pc=0x002F3B4D before-spawn esi=0x74044944 [ebp+8]=0x00000000 extra=0x0000D000
528:[PROBE] pc=0x002F3B4D after-spawn esi=0x74044944 [ebp+8]=0x00000000 extra=0x48000003
530:[PROBE] pc=0x002F3AC0 entry esi=0x740449A4 [ebp+8]=0x00000000 extra=0x740449A4
531:[PROBE] pc=0x002F3B4D before-spawn esi=0x740449A4 [ebp+8]=0x00000000 extra=0x0000D000
536:[PROBE] pc=0x002F3B4D after-spawn esi=0x740449A4 [ebp+8]=0x00000000 extra=0x48000005
539:[PROBE] pc=0x002F3AC0 entry esi=0x74044930 [ebp+8]=0x00000000 extra=0x74044930
540:[PROBE] pc=0x002F3B4D before-spawn esi=0x74044930 [ebp+8]=0x00000000 extra=0x0000A000
546:[PROBE] pc=0x002F3B4D after-spawn esi=0x74044930 [ebp+8]=0x00000000 extra=0x48000007
567:[PROBE] pc=0x002F3AC0 entry esi=0x740AA160 [ebp+8]=0x00F7FE70 extra=0x740AA160
568:[PROBE] pc=0x002F3B4D before-spawn esi=0x740AA160 [ebp+8]=0x00F7FE70 extra=0x0000A000
572:[PROBE] pc=0x002F3B4D after-spawn esi=0x740AA160 [ebp+8]=0x00F7FE70 extra=0x48000008
602:[PROBE] pc=0x002F3AC0 entry esi=0x740AA114 [ebp+8]=0x00000034 extra=0x740AA114
603:[PROBE] pc=0x002F3B4D before-spawn esi=0x740AA114 [ebp+8]=0x00000034 extra=0x0000D000
607:[PROBE] pc=0x002F3B4D after-spawn esi=0x740AA114 [ebp+8]=0x00000034 extra=0x48000009
610:[PROBE] pc=0x002F3AC0 entry esi=0x740AA150 [ebp+8]=0x01F7F144 extra=0x740AA150
611:[PROBE] pc=0x002F3B4D before-spawn esi=0x740AA150 [ebp+8]=0x01F7F144 extra=0x0000FFFF
615:[PROBE] pc=0x002F3B4D after-spawn esi=0x740AA150 [ebp+8]=0x01F7F144 extra=0x4800000A
659:[PROBE] pc=0x002F3AC0 entry esi=0x74038840 [ebp+8]=0x00000001 extra=0x74038840
660:[PROBE] pc=0x002F3B4D before-spawn esi=0x74038840 [ebp+8]=0x00000001 extra=0x0000A000
663:[PROBE] pc=0x002F3B4D after-spawn esi=0x74038840 [ebp+8]=0x00000001 extra=0x4800000F
826:[PROBE] pc=0x002F3AC0 entry esi=0x74263910 [ebp+8]=0x00000001 extra=0x74263910
827:[PROBE] pc=0x002F3B4D before-spawn esi=0x74263910 [ebp+8]=0x00000001 extra=0x0000A000
830:[PROBE] pc=0x002F3B4D after-spawn esi=0x74263910 [ebp+8]=0x00000001 extra=0x48000010
831:[PROBE] pc=0x001ED60B caller-pre esi=0x740623E0 [ebp+8]=0x74274DD0 extra=0x74274DD8
832:[PROBE] pc=0x002F3AC0 entry esi=0x74274DD8 [ebp+8]=0x74274DD0 extra=0x74274DD8
833:[PROBE] pc=0x002F3B4D before-spawn esi=0x74274DD8 [ebp+8]=0x74274DD0 extra=0x0000A000
1837:[PROBE] pc=0x002F3B4D after-spawn esi=0x00000000 [ebp+8]=0x74274DD0 extra=0xBEEF0001
1838:[PROBE] pc=0x001ED60E caller-post esi=0x00000000 [ebp+8]=0x74274DD0 extra=0xBEEF0001
```

## Pa2_Rail A/B

Both boots used the same `game_files`, settle 3.0s, and the prefix `cg_clearmenus; pause 0`. One used `campaignmap`. The other used `changemap "Pa2_Rail", 0`. Each kept `snap_003.stamp` for `Pa2_Rail`, load refcount 0, request 3.

| | campaignmap | changemap |
|---|---|---|
| Mean / std | 142.77 / 73.38 | 131.76 / 67.40 |
| FPS | 59.94 | 60.00 |
| Gamma, HDR offscreen, CAS | 1.500, on, on | 1.500, on, on |
| RT shadows / strength | on / 0.380 | on / 0.380 |
| Vertex / pixel shaders | 47 / 14 | 47 / 14 |
| Light peak | 4 | 4 |
| Accepted / candidates | 123130 / 815234 | 124260 / 823213 |
| Post-ready frames | 210 | 202 |

`frame_lights` is 0 at the scene-ready sample because that counter is cleared when a frame is encoded. `light_peak` is the level comparison. Shader counts and post-process knobs match. The per-draw combiner was not counted.

### campaignmap log

From `logs/rail-campaignmap.log`, starting at the queued command. Manifest follows.

```
2327:  [WARP] queued -> Pa2_Rail (Mining Rail) [deferredscript "cg_clearmenus; pause 0; campaignmap \"Pa2_Rail\""]
2329:  [WARP] ConExecute(deferredscript "cg_clearmenus; pause 0; campaignmap \"Pa2_Rail\"") -> ok
2330:  [WARP] map request -> Pa2_Rail (req 3) frame 1740
2337:  [FBWIN] presented 52.95 fps, guest 50.95 fps, fresh 51.95 fps
2340:  [WARP] scene ready -> Pa2_Rail (req 3) frame 1757
2341:  [WARP] present state gamma=1.500 hdr_offscreen=1 cas=1 rt_shadows=1 rt_strength=0.380 vsh=47 psh=14 frame_lights=0 light_peak=4 light_candidates=815234 light_accepted=123130 rt_frames=1252
2350:  [FBWIN] presented 14.97 fps, guest 13.97 fps, fresh 13.97 fps
2361:  [FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps
2372:  [FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps
2375:  [FBWIN] presented 59.94 fps, guest 59.94 fps, fresh 59.94 fps
```

```json
{
  "generated": "2026-11-30 19:55:21",
  "binary": "/Users/ian/projects/escape-from-butcher-bay/build/EscapeFromButcherBay",
  "levels": [
    "Pa2_Rail"
  ],
  "settle_seconds": 3.0,
  "per_boot": 1,
  "records": [
    {
      "level": "Pa2_Rail",
      "request_id": "3",
      "status": "captured",
      "scene_ready_line": "[WARP] scene ready -> Pa2_Rail (req 3) frame 1757",
      "before": {
        "path": "frames/Pa2_Rail-before.jpg",
        "mean": 34.61,
        "std": 19.84
      },
      "after": {
        "path": "frames/Pa2_Rail-after.jpg",
        "mean": 142.77,
        "std": 73.38
      },
      "reference": null,
      "boot_transitions": [
        "[WARP] scene ready -> pa1_intro (req 1) frame 387",
        "[WARP] scene ready -> pa1_thedream (req 2) frame 793"
      ],
      "notes": "",
      "provenance": {
        "level": "Pa2_Rail",
        "load_refcount": 0,
        "request_id": 3,
        "post_ready_frames": 210,
        "guest_frame": 1965,
        "ready": 1,
        "valid": 1
      },
      "provenance_ok": true,
      "presented_fps": 59.94,
      "diff_before_after": 109.87
    }
  ]
}
```

### changemap log

From `logs/rail-changemap.log`, starting at the queued command.

```
2331:  [WARP] queued -> Pa2_Rail (Mining Rail) [deferredscript "cg_clearmenus; pause 0; changemap \"Pa2_Rail\", 0"]
2333:  [WARP] ConExecute(deferredscript "cg_clearmenus; pause 0; changemap \"Pa2_Rail\", 0") -> ok
2334:  [WARP] map request -> Pa2_Rail (req 3) frame 1853
2341:  [FBWIN] presented 60.00 fps, guest 58.00 fps, fresh 59.00 fps
2351:  [FBWIN] presented 7.99 fps, guest 7.99 fps, fresh 7.99 fps
2352:  [WARP] scene ready -> Pa2_Rail (req 3) frame 1870
2353:  [WARP] present state gamma=1.500 hdr_offscreen=1 cas=1 rt_shadows=1 rt_strength=0.380 vsh=47 psh=14 frame_lights=0 light_peak=4 light_candidates=823213 light_accepted=124260 rt_frames=1260
2365:  [FBWIN] presented 60.00 fps, guest 59.00 fps, fresh 59.00 fps
2376:  [FBWIN] presented 59.94 fps, guest 59.94 fps, fresh 59.94 fps
2379:  [FBWIN] presented 59.88 fps, guest 59.88 fps, fresh 59.88 fps
```

```json
{
  "generated": "2026-11-30 19:57:12",
  "binary": "/Users/ian/projects/escape-from-butcher-bay/build/EscapeFromButcherBay",
  "levels": [
    "Pa2_Rail"
  ],
  "settle_seconds": 3.0,
  "per_boot": 1,
  "records": [
    {
      "level": "Pa2_Rail",
      "request_id": "3",
      "status": "captured",
      "scene_ready_line": "[WARP] scene ready -> Pa2_Rail (req 3) frame 1870",
      "before": {
        "path": "frames/Pa2_Rail-before.jpg",
        "mean": 34.28,
        "std": 19.92
      },
      "after": {
        "path": "frames/Pa2_Rail-after.jpg",
        "mean": 131.76,
        "std": 67.4
      },
      "reference": null,
      "boot_transitions": [
        "[WARP] scene ready -> pa1_intro (req 1) frame 391",
        "[WARP] scene ready -> pa1_thedream (req 2) frame 897"
      ],
      "notes": "",
      "provenance": {
        "level": "Pa2_Rail",
        "load_refcount": 0,
        "request_id": 3,
        "post_ready_frames": 202,
        "guest_frame": 2071,
        "ready": 1,
        "valid": 1
      },
      "provenance_ok": true,
      "presented_fps": 60.0,
      "diff_before_after": 99.11
    }
  ]
}
```

## Remaining 26 levels, snapshot while boot 4 was running

Five levels per process. `warp:` uses `campaignmap` with the same menu-clear and unpause prefix. Lit-frame rule is the verifier default (two consecutive frames with mean above 5 and std above 2). Brightness alone is not a failure. `Pa1_Intro` on boot 1 was reported `load in progress` at 60 fps with mean 134.37. The other fifteen levels in boots 1–3 were `captured` with about 60 fps.

```
[verify] boot 1: I1_Showers, Pa1_Intro, Pa1_MainFrame, Pa1_Nightvision, Pa1_Pit
[rt] reached pa1_thedream at t=69.3s
[verify]   captured req=3 mean=46.16 fps=59.99 diff=24.68
[verify]   load in progress req=4 mean=134.37 fps=60.01 diff=89.75
[verify]   captured req=5 mean=52.33 fps=60.01 diff=76.28
[verify]   captured req=6 mean=54.67 fps=60.0 diff=22.09
[verify]   captured req=7 mean=18.05 fps=60.0 diff=39.46
[verify] boot 2: Pa1_PopeJoe, Pa1_Riot, Pa1_TheDream, Pa2_Cellcrash, Pa2_FuelTransport
[rt] reached pa1_thedream at t=69.3s
[verify]   captured req=3 mean=21.56 fps=60.01 diff=21.23
[verify]   captured req=4 mean=49.17 fps=59.94 diff=31.57
[verify]   captured req=5 mean=47.89 fps=60.0 diff=21.54
[verify]   captured req=6 mean=50.56 fps=59.94 diff=27.12
[verify]   captured req=7 mean=41.8 fps=60.0 diff=25.4
[verify] boot 3: Pa2_Intro, Pa2_Lair, Pa2_M_Entrance, Pa2_M_Exit, Pa2_M_Lower
[rt] reached pa1_thedream at t=65.7s
[verify]   captured req=3 mean=68.05 fps=59.88 diff=40.23
[verify]   captured req=4 mean=121.38 fps=60.01 diff=66.53
[verify]   captured req=5 mean=51.07 fps=60.0 diff=74.16
[verify]   captured req=6 mean=17.79 fps=60.01 diff=34.19
[verify]   captured req=7 mean=53.36 fps=60.0 diff=37.05
[verify] boot 4: Pa2_M_Rift, Pa2_M_Upper, Pa2_Transport, Pa2_WorkPass, Pa2_t17
[rt] reached pa1_thedream at t=65.7s
[verify]   captured req=3 mean=14.95 fps=54.72 diff=32.27
[verify]   no frame after scene ready req=4 mean=None fps=58.94 diff=None
[verify]   no frame after scene ready req=5 mean=None fps=60.94 diff=None
[verify]   no frame after scene ready req=6 mean=None fps=54.0 diff=None
[verify]   no frame after scene ready req=7 mean=None fps=60.0 diff=None
[verify] boot 5: Pa2_t17_base, Pa2_t19, Pa3_FinalBattle, Pa3_Intro, Pa3_PowerShutDown
```

Boot logs copied so far: `logs/batch-boot-01.txt`, `logs/batch-boot-02.txt`, `logs/batch-boot-03.txt`.
