# Function mapping progress, 2026-12-06

The goal is 100% so a mod can hook a named function instead of a raw address. Two numbers are
tracked, and the first one is the headline:

- **Total mapping** = labelled vtable slots / 11,584 registry slots. A labelled slot tells a
  modder which game function sits behind a virtual call, which is the hook surface.
- **Observed naming** = named functions / 2,871 functions the profile dumps ever saw. The other
  22,041 recompiled functions have never been observed and no current evidence can name them.

Rows are added every ten minutes while the mapping session runs; automated checkpoints are
labelled as such. The table is the running record, so a row is never edited after it is written. The work is on branch
`naming/model-subclass-slots` and reaches `main` only through a pull request with green checks.

| time (CST) | slots labelled | total mapping | observed named | naming | what changed |
|---|---|---|---|---|---|
































| 18:07 | 8,067 / 11,629 | 69.37% | 688 / 2,871 | 23.96% | session start; `CRenderContextCapture` batch was already committed on the branch |
| 18:14 | 8,688 / 11,629 | 74.71% | 688 / 2,871 | 23.96% | 621 `CXR_Model_*` subclass slots labelled from body identity; `CXR_Model_FogVolume` now complete |
| 18:17 | 9,289 / 11,629 | 79.88% | 688 / 2,871 | 23.96% | 601 more observed slots across 125 classes; the `CWRes_*` family is complete; 35 classes solved |
| 18:20 | 9,435 / 11,477 | 82.21% | 688 / 2,871 | 23.96% | 152 phantom rows cut from 20 classes; `CWRes_Wave` complete; 22 labels with no table row no longer counted |
| 18:24 | 9,482 / 11,477 | 82.62% | 688 / 2,871 | 23.96% | 47 CMWnd override slots from now-labelled bases; inheritance/override passes now read the new tables |
| 18:27 | 9,523 / 11,584 | 82.21% | 688 / 2,871 | 23.96% | five missing class tables recovered (107 slots); 41 labelled; the share dips because the denominator is now truer |
| 18:30 | 9,528 / 11,584 | 82.25% | 693 / 2,871 | 24.14% | five BSP2 overrides named from the aligned BSP4 table; adjustor thunk refused |
| 18:34 | 9,537 / 11,584 | 82.33% | 693 / 2,871 | 24.14% | nine destructor slots labelled; nine classes fully solved |
| 18:36 | 9,541 / 11,584 | 82.36% | 693 / 2,871 | 24.14% | three GenEnv OnOperate overrides and NavGraph GetNodePosition; thirteen classes closed in total |
| 18:39 | 9,559 / 11,584 | 82.52% | 693 / 2,871 | 24.14% | six descriptor getters, ten destructors, console state hook and keyframe assignment; seven more classes closed |
| 18:41 | 9,563 / 11,584 | 82.55% | 693 / 2,871 | 24.14% | four CMWnd subclasses completed at their single appended virtual |
| 18:42 | 9,563 / 11,584 | 82.55% | 693 / 2,871 | 24.14% | automatic checkpoint; no new batch since the previous row |
| 18:44 | 9,575 / 11,584 | 82.66% | 693 / 2,871 | 24.14% | propagation rerun: four button subclasses inherit Create, five aligned overrides; twelve labels |
| 18:47 | 9,575 / 11,584 | 82.66% | 693 / 2,871 | 24.14% | eighteen wrong operator debug-slot labels corrected to OnDebugDump; no coverage change |
| 18:49 | 9,575 / 11,584 | 82.66% | 693 / 2,871 | 24.14% | nine operator UVW slots corrected to UVW_AddTransform; same folded-body check |
| 18:50 | 9,575 / 11,584 | 82.66% | 693 / 2,871 | 24.14% | automatic checkpoint; no new batch since the previous row |
| 18:51 | 9,614 / 11,584 | 82.99% | 693 / 2,871 | 24.14% | operator base layout pinned; 39 slots filled and fifteen classes completed |
| 18:53 | 9,622 / 11,584 | 83.06% | 693 / 2,871 | 24.14% | four more CMWnd subclasses completed; eight slots |
| 18:54 | 9,668 / 11,584 | 83.46% | 693 / 2,871 | 24.14% | three CRPG base slots named; inheritance adds 42, two classes complete |
| 18:56 | 9,841 / 11,584 | 84.95% | 693 / 2,871 | 24.14% | model base layout from FogVolume applied; 173 slots |
| 18:58 | 9,858 / 11,584 | 85.10% | 693 / 2,871 | 24.14% | eighteen CubeMenu ProcessKey overrides labelled |
| 19:00 | 9,858 / 11,584 | 85.10% | 693 / 2,871 | 24.14% | automatic checkpoint; no new batch since the previous row |
| 19:01 | 9,860 / 11,584 | 85.12% | 694 / 2,871 | 24.17% | BSP2 Phys_IntersectSphere named between its two labelled neighbours |
| 19:05 | 9,937 / 11,580 | 85.81% | 694 / 2,871 | 24.17% | four phantom base rows trimmed; 78 item-block slots labelled |
| 19:07 | 9,937 / 11,580 | 85.81% | 700 / 2,871 | 24.38% | six observed functions named from their already-pinned slots |
| 19:09 | 9,979 / 11,580 | 86.17% | 700 / 2,871 | 24.38% | model physics block filled from the BSP4 anchors; 42 slots |
| 19:10 | 9,979 / 11,580 | 86.17% | 700 / 2,871 | 24.38% | automatic checkpoint; no new batch since the previous row |
| 19:11 | 9,979 / 11,580 | 86.17% | 702 / 2,871 | 24.45% | two model collision implementations named from the new physics labels |
| 19:13 | 9,996 / 11,580 | 86.32% | 702 / 2,871 | 24.45% | seventeen CubeMenu SetDynamicLocalKey slots labelled; one class complete |
| 19:15 | 10,179 / 11,580 | 87.90% | 702 / 2,871 | 24.45% | CMWnd override sweep: 183 slots across the window subclasses; eight classes complete |
| 19:18 | 10,314 / 11,580 | 89.07% | 702 / 2,871 | 24.45% | getters, destructors, OnPrecache and family base offsets; 135 slots |
| 19:20 | 10,314 / 11,580 | 89.07% | 702 / 2,871 | 24.45% | automatic checkpoint; no new batch since the previous row |
| 19:21 | 10,347 / 11,580 | 89.35% | 702 / 2,871 | 24.45% | CObj names normalised; 33 twin-body labels; one class complete |
| 19:25 | 10,375 / 11,580 | 89.59% | 702 / 2,871 | 24.45% | append blocks read from class declarations; seven classes complete |
| 19:26 | 10,395 / 11,580 | 89.77% | 702 / 2,871 | 24.45% | CubeMenu button-press block filled; nineteen classes complete |
| 19:29 | 10,399 / 11,580 | 89.80% | 702 / 2,871 | 24.45% | four Create overloads named from their base call; four classes complete |
| 19:30 | 10,399 / 11,580 | 89.80% | 702 / 2,871 | 24.45% | automatic checkpoint; no new batch since the previous row |
| 19:31 | 10,407 / 11,580 | 89.87% | 702 / 2,871 | 24.45% | button Execute and dump hooks labelled; four classes complete |
| 19:34 | 10,421 / 11,580 | 89.99% | 702 / 2,871 | 24.45% | declaration-matched slots filled; four more classes complete |
| 19:36 | 10,436 / 11,580 | 90.12% | 702 / 2,871 | 24.45% | block-nav builder's fourteen appends; map crosses ninety percent |
| 19:37 | 10,467 / 11,580 | 90.39% | 702 / 2,871 | 24.45% | CRPG summon and creature-attack appends labelled; two classes complete |
| 19:40 | 10,470 / 11,580 | 90.41% | 702 / 2,871 | 24.45% | automatic checkpoint; numbers moved since the previous row |
| 19:40 | 10,470 / 11,580 | 90.41% | 702 / 2,871 | 24.45% | edit and rect Create overloads labelled; one class complete |
| 19:41 | 10,477 / 11,580 | 90.47% | 702 / 2,871 | 24.45% | six weapon Summon overrides labelled |
| 19:45 | 10,479 / 11,580 | 90.49% | 702 / 2,871 | 24.45% | edit EvaluateKey overloads labelled from the TEXT key; two classes complete |
| 19:47 | 10,489 / 11,580 | 90.58% | 702 / 2,871 | 24.45% | near-common family offsets: ten texture and animation slots |
| 19:50 | 10,489 / 11,580 | 90.58% | 702 / 2,871 | 24.45% | automatic checkpoint; no new batch since the previous row |
| 19:53 | 10,505 / 11,580 | 90.72% | 702 / 2,871 | 24.45% | inherited GetMedium defaults labelled; eleven classes complete |
| 19:55 | 10,514 / 11,580 | 90.79% | 702 / 2,871 | 24.45% | model medium query named from the caller's offset; five classes complete |
| 19:57 | 10,529 / 11,580 | 90.92% | 702 / 2,871 | 24.45% | wire container's fifteen virtuals named from its callers; one class complete |
| 19:59 | 10,532 / 11,580 | 90.95% | 702 / 2,871 | 24.45% | three inherited particle-container slots |
| 20:00 | 10,532 / 11,580 | 90.95% | 702 / 2,871 | 24.45% | automatic checkpoint; no new batch since the previous row |
| 20:02 | 10,533 / 11,580 | 90.96% | 702 / 2,871 | 24.45% | file requester's key evaluator; one class complete |
| 20:05 | 10,614 / 11,580 | 91.66% | 702 / 2,871 | 24.45% | item tail's seven-slot signature run propagates through the weapon hierarchy |
| 20:07 | 10,614 / 11,580 | 91.66% | 702 / 2,871 | 24.45% | two conflicting slot names resolved; a test now forbids them |
| 20:10 | 10,628 / 11,580 | 91.78% | 702 / 2,871 | 24.45% | automatic checkpoint; numbers moved since the previous row |
| 20:10 | 10,628 / 11,580 | 91.78% | 702 / 2,871 | 24.45% | world client and server rows aligned to their declarations; fourteen slots |
| 20:13 | 10,643 / 11,580 | 91.91% | 702 / 2,871 | 24.45% | deduplicated declaration order fills fifteen world slots |
| 20:15 | 10,659 / 11,580 | 92.05% | 702 / 2,871 | 24.45% | map-data resource getters; map crosses ninety-two percent |
| 20:17 | 10,666 / 11,580 | 92.11% | 702 / 2,871 | 24.45% | pathfinder runs and one client sound slot |
| 20:18 | 10,676 / 11,580 | 92.19% | 702 / 2,871 | 24.45% | eight weapon overrides and one core sound slot |
| 20:20 | 10,680 / 11,580 | 92.23% | 702 / 2,871 | 24.45% | automatic checkpoint; no new batch since the previous row |
| 20:20 | 10,680 / 11,580 | 92.23% | 702 / 2,871 | 24.45% | medium-description wrapper named in four classes |
| 20:21 | 10,688 / 11,580 | 92.30% | 702 / 2,871 | 24.45% | world vis-box and selection slots by signature |
| 20:24 | 10,704 / 11,580 | 92.44% | 702 / 2,871 | 24.45% | unique-window signatures fill sixteen slots |
| 20:28 | 10,704 / 11,580 | 92.44% | 702 / 2,871 | 24.45% | the alignment fill rules become a tool with tests |
| 20:30 | 10,705 / 11,580 | 92.44% | 702 / 2,871 | 24.45% | Xbox render context complete; seventy percent of classes solved |
| 20:30 | 10,705 / 11,580 | 92.44% | 702 / 2,871 | 24.45% | automatic checkpoint; numbers moved since the previous row |
| 20:32 | 10,707 / 11,580 | 92.46% | 702 / 2,871 | 24.45% | decal container complete; two positional virtuals |
| 20:36 | 10,707 / 11,580 | 92.46% | 703 / 2,871 | 24.49% | BSP2 medium body gains its symbol row |
| 20:39 | 10,721 / 11,580 | 92.58% | 703 / 2,871 | 24.49% | item ammo getter named across thirteen classes |
| 20:40 | 10,743 / 11,580 | 92.77% | 703 / 2,871 | 24.49% | automatic checkpoint; numbers moved since the previous row |
| 20:41 | 10,743 / 11,580 | 92.77% | 703 / 2,871 | 24.49% | item ammo-check run named; twenty-two slots |
| 20:43 | 10,780 / 11,580 | 93.09% | 703 / 2,871 | 24.49% | ammo setter and its two neighbours; map crosses ninety-three percent |
| 20:46 | 10,783 / 11,580 | 93.12% | 703 / 2,871 | 24.49% | identical bodies at identical offsets; three slots |
| 20:49 | 10,783 / 11,580 | 93.12% | 703 / 2,871 | 24.49% | no new forcing evidence; citation audit refreshed to 351 uncited |
| 20:50 | 10,783 / 11,580 | 93.12% | 705 / 2,871 | 24.56% | automatic checkpoint; no new batch since the previous row |
| 20:50 | 10,783 / 11,580 | 93.12% | 705 / 2,871 | 24.56% | the two ammo getter bodies become hookable names |
| 20:55 | 10,783 / 11,580 | 93.12% | 705 / 2,871 | 24.56% | no new labels; all local checks and the audit rerun green |
| 20:56 | 10,793 / 11,580 | 93.20% | 705 / 2,871 | 24.56% | texture containers' GetName, read from the base table |
| 20:58 | 10,793 / 11,580 | 93.20% | 705 / 2,871 | 24.56% | GetName confirmed by its format literal; ten labels raised to high |
| 21:00 | 10,793 / 11,580 | 93.20% | 705 / 2,871 | 24.56% | automatic checkpoint; no new batch since the previous row |
| 21:02 | 10,798 / 11,580 | 93.25% | 705 / 2,871 | 24.56% | unique reference literals name five slots; engine class complete |
| 21:04 | 10,799 / 11,580 | 93.26% | 705 / 2,871 | 24.56% | display context registers its console settings; one slot |
| 21:06 | 10,800 / 11,580 | 93.26% | 705 / 2,871 | 24.56% | application render slot from the overbright literal |
| 21:09 | 10,799 / 11,580 | 93.26% | 705 / 2,871 | 24.56% | OnRender retracted after the signature check; Create downgraded |
| 21:10 | 10,799 / 11,580 | 93.26% | 705 / 2,871 | 24.56% | automatic checkpoint; no new batch since the previous row |
| 21:13 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | engine precache body becomes a hookable name |
| 21:14 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | no new labels; the map-data resource ids 14, 16, 19 recorded |
| 09:14 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | owner confirms no 2004 headers exist; the ceiling recorded |

| 21:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 21:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 21:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 21:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 22:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 22:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 22:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 22:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 22:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 22:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 23:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 23:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 23:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 23:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 23:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 23:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 00:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 00:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 00:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 00:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 00:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 00:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 01:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 01:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 01:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 01:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 01:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 01:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 02:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 02:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 02:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 02:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 02:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 02:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 03:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 03:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 03:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 03:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 03:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 03:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 04:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 04:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 04:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 04:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 04:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 04:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 05:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 05:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 05:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 05:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 05:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 05:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 06:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 06:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 06:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 06:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 06:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 06:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 07:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 07:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 07:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 07:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 07:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 07:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 08:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 08:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 08:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 08:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 08:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 08:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 09:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 09:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 09:20 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 09:30 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 09:40 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 09:50 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 10:00 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |

| 10:10 | 10,799 / 11,580 | 93.26% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |
| 10:16 | 10,827 / 11,580 | 93.50% | 706 / 2,871 | 24.59% | the PC build's exported vtables name 28 slots; three classes complete |

| 10:20 | 10,827 / 11,580 | 93.50% | 706 / 2,871 | 24.59% | automatic checkpoint; no new batch since the previous row |
| 10:26 | 10,827 / 11,580 | 93.50% | 706 / 2,871 | 24.59% | the game DLLs export no method names; scope-string route rejected |
| 10:30 | 10,826 / 11,580 | 93.49% | 705 / 2,871 | 24.56% | duplicate OnPrecache withdrawn; the slot was not the engine's |
| 10:36 | 10,826 / 11,580 | 93.49% | 705 / 2,871 | 24.56% | the hook resolver gains 9,773 Class::Method slot names |

## What is left for 100%

- **781 unlabelled slots.** 43 observed ones remain, all pointing at bodies with no symbol
  yet. The model tables hold 346 (mostly the unobserved bodies); the rest are spread over the
  remaining classes, led by `CWorld_ServerCore`, `CWorld_ClientCore`, `CWClient_Mod`,
  `CWServer_Mod`, `CXR_Anim_Sequence` and `CMapData`.
- **2,169 observed functions still unnamed.** Every one carries a written reason; none is a
  deferred stamp. They need a reader per body, roughly 3-5 names per 40 bodies at the measured rate.
- **22,041 never-observed functions.** The literal objective includes them, but no capture has
  seen them, so no call-site or slot anchor exists. Reaching them needs a new capture strategy
  (instrument every entry point) before naming can start.
