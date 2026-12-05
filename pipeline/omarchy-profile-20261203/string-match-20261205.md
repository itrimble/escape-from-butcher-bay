# String-literal matches against the 2006 reference tree, 5 Dec 2026

Passes 2 and 3 named eight functions by finding the one reference body whose tests, constants
and strings the shipped body reproduces, one function at a time. This pass automates the
string half of that comparison: every unnamed observed function is scored against every
function definition in `/tmp/sbengine/Source` by the distinctive literals the two share, in
order. It writes a review queue, not names.

## Method

1. `game_files/default.xbe` gives 3,844 printable, NUL-terminated chunks of six or more
   characters in `.rdata` (0x4EE380-0x536CC0). `.rdata`'s file shift is 0xF380 in the
   section table, so a body's data-address immediate resolves to text at `va - 0xF380`.
   Spot checks: 0x4EFF38 is `deferredscriptgrabscreen "cg_submenu \"error_reconnect\""`,
   0x4F0230 is `SYSTEM`, 0x501E9C is `DEMOFILTERROT`.
2. 24,912 generated bodies (`src/recomp/gen/*.c` plus `src/recomp_missing_entries.c`) are
   read between the generator's `Original:` bounds. Each one's `.rdata` immediates become an
   ordered literal list. A literal carried by more than 200 generated bodies is a generic
   message and is dropped; on this image none reaches that count (the largest, `SYSTEM`, is
   in 141 bodies), so the filter removed nothing and only guards future runs.
3. The reference index: 118,114 brace pairs in 1,677 `.cpp`/`.h` files yield 35,313 function
   definitions (26,111 distinct qualified names), of which 7,040 carry at least one literal.
4. For each shipped function, reference functions are ranked by how many of its distinctive
   literals they contain in the same relative order (longest increasing subsequence over the
   reference positions).

Confidence:

| | rule |
|---|---|
| high | two or more distinctive literals match, or one of them is at least 20 characters, and one reference function is the unique best |
| medium | exactly one literal matches and that function name is defined once in the tree |
| none | everything else, including every tie |

## Result

| | |
|---|---|
| observed VAs | 2,871 |
| named in `known_symbols.csv` | 384 |
| unnamed observed VAs | 2,487 |
| searched | 2,486 (0x0041A0D4 falls outside every generated `Original:` range) |
| with at least one distinctive literal | 97 |
| distinctive literals, but none shared with the tree | 33 |
| shared, but no unique candidate (tie or one short literal) | 47 |
| **unique high-confidence candidate** | **16** |
| medium candidate | 1 |

The ceiling is the corpus: only 1,060 of 24,912 generated bodies reference a string of six
characters or more at all, and the unnamed 2,486 follow the same ratio. A body that builds
its text with `CStrF` or passes a resource name through a table gives this method nothing.

## The ten strongest

| # | VA | reference function | shared literals (in order) | score |
|---|---|---|---|---|
| 1 | `0x00171950` | `CWObject_Character::OnClientNetMsg` (WObj_CharMsg.cpp:5597) | `SYSTEM`, `GAME_VIBRATION`, `SYSTEM.SURFACECONTEXT`, `holeskin01_01`, `holeskin02_01`, `holeskin03_01`, `bruise01`-`bruise05` | 11 |
| 2 | `0x000125C0` | `CGameContextMod::RenderSplitScreenGUI` (WGameContextMain.cpp:212) | `GUI_SPLITBAR02_01` … `GUI_SPLITBAR02_07` | 7 |
| 3 | `0x00016610` | `CRC_ConsoleRender::RenderRect` (XRApp.cpp:383) | `SYSTEM.TEXTURECONTEXT`, `CONSOLE_BG`, `CONSOLE_DBORDER`, `CONSOLE_ORNAMENT`, `CONSOLE_LBORDER` | 5 |
| 4 | `0x00022F10` | `CGameContext::Refresh` (WGameContext.cpp:1777) | `SYSTEM`, `Timedemo\Fps`, `Timedemo\Time`, `Timedemo\Frames`, `SYSTEM.CONSOLE` | 5 |
| 5 | `0x00064470` | `CWObject_GameP4::OnClientCommand` (WObj_GameMod.cpp:1457) | `menutrigger%i`, `WINDOW`, `infoscreen`, `GUI_LOAD_01` | 4 |
| 6 | `0x00012970` | `CGameContextMod::Render_Loading` (WGameContextMain.cpp:404) | `GUI_Splash02`, `SYSTEM`, `XFC:HEADINGS` | 3 |
| 7 | `0x0005D9B0` | `CWObject_GameCore::OnClientRefresh` (WObj_GameCore.cpp:2252) | `SYSTEM`, `SND_VOLUMEMUSIC`, `SND_VOLUMESFX` | 3 |
| 8 | `0x0005F200` | `CWObject_GameCore::DrawFocusFrame` (WObj_GameCore.cpp:2899) | `SYSTEM`, `FOCUSFRAME_ENABLED`, `NOPREDICT` | 3 |
| 9 | `0x001410C0` | `CWObject_Character::Char_ProcessControl` (WObj_Char.cpp:3921) | `tried to cheat.`, `Failed to summon %s`, `Summon is cheat protected.` | 3 |
| 10 | `0x00169590` | `CWObject_Character::OnRefresh_Mechanics` (WObj_CharMechanics.cpp:7114) | `control_camera_assist`, `control_target_assist`, `control_cameramode` | 3 |

What the shipped bodies add, and what was checked:

- **1.** The reference declares `static const char* lpDecalSurf[] = { "holeskin01_01", …,
  "char_chesthole" }` at line 5796, inside `OnClientNetMsg`, and the shipped body has the same
  table minus its last element — a build difference, not a different function. The three
  `holeskin*` names, `GAME_VIBRATION` and the five `bruise*` names occur in one other
  reference function each at most.
- **2.** The reference's only literals are the seven split-bar textures, in two arrays
  (3 horizontal, 4 vertical); the shipped body pushes exactly those seven and nothing else.
- **3.** The reference and the body share all five texture names in the shipped order; the
  body is 644 instructions.
- **4.** Shares the three `Timedemo\*` keys and `SYSTEM.CONSOLE`. The body also pushes
  `disconnect` and `cg_rootmenu "select_profile"`, which `Refresh` carries as
  `disconnect()` and `cg_rootmenu("select_profile")` — the shipped build spells the
  parentheses as spaces, which is why they did not count as shared.
- **6.** Ranked 22nd on callee set in `internal-fn-names-20261205.md` and left unresolved
  there; the string evidence points at the loading-screen driver. `cg_clearmenus` is the one
  shipped literal the reference body does not carry in that spelling.
- **7.** The reference function's entire literal set is these three, and the body has all
  three, so nothing in the source argues against it; the earlier callee pass read the same
  volume apply but could not choose between two owners.
- **9.** Only three of the reference function's 56 literals, but each is unique in the tree.
  The shipped body also carries `__GAMECONTROL__`, `gui_night_on`, `gui_night_off`, which
  `Char_ProcessControl` does not contain — the shipped body merges more command handling
  than the 2006 body, so the name covers the largest part of it, not all of it.
- **10.** All three registry keys are unique to this function (`WObj_CharMechanics.cpp:7158`).

## The rest of the high set, for review

| VA | reference function | shared / reference literals | note |
|---|---|---|---|
| `0x00181A90` | `CWO_Clientdata_Character_AnimGraph::Effect_MessageSender` (WAG_ClientData_Game.cpp:2307) | 3 / 4 | `D_Body_Dragdoll001`, `TerminateMe.Action_Die`, `WeaponSwitch_Equip.Action_GotoMe`; an earlier pass refused this VA for mixing server and client subsystems |
| `0x001C0B70` | `CMWnd_ModButton::EvaluateKey` (MWinCtrlMod.cpp:2441) | 3 / 3 | 74 instructions; the reference is the four-branch key reader |
| `0x000188D0` | `CXRealityApp::RenderStats` (XRApp.cpp:4021) | 2 / 28 | `SPECIAL_TURTLE` is unique; the body also has `Renderer statistics is disabled`, `vid_overbright`, `CAPTURE.XSC`, which fit a stats page. `client-block-slots-20261205.md` read this VA as the `CWClient_Mod+0x510` inventory renderer, so the two readings disagree and the row needs a body read |
| `0x00024B90` | `CGameContext::RenderGUI` (WGameContext.cpp:2972) | 2 / 5 | `XFC:TEXT` twice and `STARTING CUTSCENE` once, in the reference's order; this VA was not in either earlier ranked tranche |
| `0x00363960` | `CXR_Model_BSP::OnPrecache` (WBSPModel.cpp:2838) | 2 / 15 | **weakest high row.** The body has the `SYSTEM.TEXTURECONTEXT` lookup and `LIGHT_PHONG1`, but none of the 13 other texture names the reference precaches, although those strings exist in the image |
| `0x00400A20` | `CDisplayContext::PageFlip` (MDisplay.cpp:113) | 2 / 10 | The body's `T:\ScreenShots` and `\Screen%.2d.TGA` sit in PageFlip's screenshot branch, but the body is 204 instructions where the reference function is several times larger; it may be a piece the 2004 build split out |
| `0x000AF720` | medium — `CAI_Core::HandleBrokenLights` (AICore.cpp:875) | 1 / 1 | `Broken light` is used once in the tree, inside a 30-line AI impulse handler; the body is 105 instructions |

Opened the reference body for `0x000125C0`, `0x001C0B70`, `0x00171950`, `0x00024B90`,
`0x0005D9B0`, `0x000AF720`, `0x00363960` and `0x00400A20`; opened the shipped body for
`0x00363960`, `0x00024B90` and `0x000AF720`. The rest were ranked from the two literal lists
and the shipped body's size, not line by line.

## Where this can be wrong

- **Generic messages.** The filter is per-function document frequency, so a string shared by
  60 functions survives. `SYSTEM` is in 141 shipped and 186 reference functions;
  `SYSTEM.TEXTURECONTEXT` is in 92 reference functions. Every high row here has at least one
  literal with reference frequency 1-3, but the rows that pair one generic key with one
  specific one (`0x000188D0`, `0x00363960`, `0x00400A20`) are the ones to read first.
- **Shared helpers and inlines.** A body that inlines a header method reproduces the inline's
  literals, and the index then names the inline's owner rather than the caller. The index does
  not distinguish a `.h` inline from a `.cpp` definition, so this risk is structural, not
  incidental.
- **Merged and split bodies.** `0x001410C0` carries literals from more than one reference
  function; `0x00400A20` and `0x00363960` look like pieces of larger reference functions. The
  score ranks a body against one function even when the body covers two.
- **Build drift.** Command strings differ between the two builds by punctuation
  (`changemap "` against `changemap("`, `disconnect` against `disconnect()`), so a true pair
  loses literals it should have shared, and a drifted string can look like a near miss.
- **Preprocessor.** Comments are stripped but `#if 0` and platform branches are not evaluated,
  and a literal inside a macro argument that is stringised never appears as a literal on
  either side. None of the 16 reference bodies has an `#if 0` within 400 lines of its
  definition, but the parser cannot prove that for the tree as a whole.
- **Short and built strings.** Anything under six characters is invisible (`TEXT`, `RGN`,
  `P5`), as is anything assembled at run time.
- **`.data` indirection.** Following a `.data` slot one level to the string it points at was
  implemented and then removed: only 48 generated immediates fall in the file-backed part of
  `.data` and none resolves to a string, while the broader variant produced four different
  functions all matching `CSystemCore::CreateTextureContext`. The table of pointers is not
  evidence of the string the body uses.
- **Ties are dropped, not reported.** Two reference functions with the same score and the
  same literal count leave the VA unnamed. That is the precision-first reading of the rule,
  but it hides some near-duplicate overloads.

## Parser accuracy and its limits

35,313 definitions from 118,114 brace pairs; 7,040 of them carry a literal. A sample of twelve
files gave 79 definitions in 249 brace pairs, and every name in that sample was a real
function or constructor. Known failure modes:

- a definition whose signature is longer than the 400-character window before its `{` is
  missed;
- a call followed by a block can pass as a definition (the sample produced `CDA_Referable`, an
  inline constructor named without its class);
- an inline member defined inside its class body keeps the unqualified name, so the
  "unique in the tree" test for medium is stricter than the name suggests;
- an unbalanced `#if` shifts which brace closes which function;
- a literal assigned in a constructor initialiser list outside the body is not counted.

## Reproduction

```
$ time python3 tools/function_names/string_match.py
image strings: 3844 printable chunks in .rdata
generated bodies: 24912; generic literals dropped (df > 200): 0 of 2950
unnamed observed functions searched: 2486 of 2487 (1 without a generated body)
  with at least one distinctive literal: 97
reference functions with literals: 7040
high confidence: 16  medium: 1
wrote tools/function_names/string_matches.csv
python3 tools/function_names/string_match.py  14.29s user 0.11s system 98% cpu 14.600 total
```

Two runs produce a byte-identical CSV (`diff` clean), sorted by VA. `--source` points at
another checkout and `--show N` prints the strongest candidates.

## Files changed

- `tools/function_names/string_match.py` — new; stdlib only.
- `tools/function_names/string_matches.csv` — new; 17 rows (16 high, 1 medium).
- `pipeline/omarchy-profile-20261203/string-match-20261205.md` — this report.

`known_symbols.csv`, the dispositions, the slot tables, the dumps and `/tmp/sbengine` were not
touched; no name was appended anywhere. `REPO_MAP.md` was not regenerated, because this task
forbids editing it — the map is now stale by one file until `scripts/gen_repo_map.py` is run.

## Verification

```
$ python3 -m unittest discover -s tools/function_names/tests -p 'test_*.py' -q
Ran 18 tests in 0.040s
OK

$ python3 tools/function_names/coverage.py --audit-parser
pause    : 548 (expected 548)
move     : 442 (expected 442)
interact : 449 (expected 449)
attack   : 818 (expected 818)
parser audit                   : PASS
```
