# Scene-ready visual verification

Generated 2026-11-30 15:48:46 · 13 levels · settle 3s after the guest's scene-ready line.

Each level gets its own boot. The `before` frame is the tutorial
courtyard the game boots into; the `after` frame is captured once the
guest reported the requested level loaded. `diff` is the mean absolute
difference between the two, so a small value would mean the picture
did not change even though the guest said the load finished.

| Level | Status | Req | Before mean | After mean | Diff before/after | Reference |
|---|---|---|---|---|---|---|
| `Pa1_Arrival` | captured | 3 | 34.5 | 64.7 | 35.57 | yes |
| `Pa1_PrisonArea` | captured | 3 | 34.55 | 38.25 | 22.49 | yes |
| `Pa1_Aquila` | captured | 3 | 34.27 | 19.88 | 18.46 | yes |
| `Pa2_Courtyard` | captured | 3 | 34.54 | 38.5 | 16.46 | yes |
| `Pa2_Hangar` | captured | 3 | 34.5 | 46.53 | 22.25 | yes |
| `Pa2_Diner` | captured | 3 | 34.49 | 54.59 | 25.28 | yes |
| `Pa3_CorpOffice` | captured | 3 | 34.46 | 70.31 | 39.82 | yes |
| `Pa3_CryoPyramids` | captured | 3 | 34.44 | 82.99 | 53.3 | yes |
| `I1_Pigsville` | captured | 3 | 34.54 | 54.89 | 29.92 | yes |
| `I1_Abbott` | no frame after scene ready | 3 | 34.55 |  |  | no |
| `Pa2_PrisonExit` | captured | 3 | 34.49 | 38.43 | 16.31 | no |
| `Pa2_Rail` | captured | 3 | 34.49 | 130.89 | 98.13 | no |
| `Pa1_Infirmary` | captured | 3 | 34.57 | 50.58 | 25.13 | no |

## Contact sheets

![sheet-01](sheet-01.jpg)

![sheet-02](sheet-02.jpg)


## Comparisons

### Pa1_Arrival — captured

![Pa1_Arrival](compare/Pa1_Arrival.jpg)

### Pa1_PrisonArea — captured

![Pa1_PrisonArea](compare/Pa1_PrisonArea.jpg)

### Pa1_Aquila — captured

![Pa1_Aquila](compare/Pa1_Aquila.jpg)

### Pa2_Courtyard — captured

![Pa2_Courtyard](compare/Pa2_Courtyard.jpg)

### Pa2_Hangar — captured

![Pa2_Hangar](compare/Pa2_Hangar.jpg)

### Pa2_Diner — captured

![Pa2_Diner](compare/Pa2_Diner.jpg)

### Pa3_CorpOffice — captured

![Pa3_CorpOffice](compare/Pa3_CorpOffice.jpg)

### Pa3_CryoPyramids — captured

![Pa3_CryoPyramids](compare/Pa3_CryoPyramids.jpg)

### I1_Pigsville — captured

![I1_Pigsville](compare/I1_Pigsville.jpg)

### Pa2_PrisonExit — captured

![Pa2_PrisonExit](compare/Pa2_PrisonExit.jpg)

### Pa2_Rail — captured

![Pa2_Rail](compare/Pa2_Rail.jpg)

### Pa1_Infirmary — captured

![Pa1_Infirmary](compare/Pa1_Infirmary.jpg)

