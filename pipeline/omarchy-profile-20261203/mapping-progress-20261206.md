# Function mapping progress, 2026-12-06

The goal is 100% so a mod can hook a named function instead of a raw address. Two numbers are
tracked, and the first one is the headline:

- **Total mapping** = labelled vtable slots / 11,629 registry slots. A labelled slot tells a
  modder which game function sits behind a virtual call, which is the hook surface.
- **Observed naming** = named functions / 2,871 functions the profile dumps ever saw. The other
  22,041 recompiled functions have never been observed and no current evidence can name them.

Rows are added at least every ten minutes while the mapping session runs. The work is on branch
`naming/model-subclass-slots` and reaches `main` only through a pull request with green checks.

| time (CST) | slots labelled | total mapping | observed named | naming | what changed |
|---|---|---|---|---|---|
| 18:07 | 8,067 / 11,629 | 69.37% | 688 / 2,871 | 23.96% | session start; `CRenderContextCapture` batch was already committed on the branch |
| 18:14 | 8,688 / 11,629 | 74.71% | 688 / 2,871 | 23.96% | 621 `CXR_Model_*` subclass slots labelled from body identity; `CXR_Model_FogVolume` now complete |
| 18:17 | 9,289 / 11,629 | 79.88% | 688 / 2,871 | 23.96% | 601 more observed slots across 125 classes; the `CWRes_*` family is complete; 35 classes solved |

## What is left for 100%

- **2,340 unlabelled slots.** 90 of the observed ones remain: 62 sit past a table end and need
  the over-read rows cut, and 28 point at bodies with no symbol yet. The model tables still hold
  291 (mostly 110 distinct unobserved bodies plus the `CXR_Model_RocketTrail` tail), and the rest
  are spread over 190 classes, led by `CWorld_ServerCore`, `CWServer_Mod`, `CWorld_ClientCore`
  and `CWClient_Mod`.
- **2,183 observed functions still unnamed.** Every one carries a written reason; none is a
  deferred stamp. They need a reader per body, roughly 3-5 names per 40 bodies at the measured rate.
- **22,041 never-observed functions.** The literal objective includes them, but no capture has
  seen them, so no call-site or slot anchor exists. Reaching them needs a new capture strategy
  (instrument every entry point) before naming can start.
