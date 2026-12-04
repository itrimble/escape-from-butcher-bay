# Differential naming pass 2, 2026-12-05

Same capture, same five dumps, a ranked second tranche. Pass 1 is
`naming-pass-20261205.md`; this pass reads the candidates its ranking never reached and adds
the tooling to rank them.

## Shortlist

`tools/function_names/shortlist.py` reads the parser's JSON diff and the generated bodies and
ranks the `status=review` rows. Run from the project root, after the parser:

```bash
python3 tools/function_names/name_from_profile.py \
  --control pipeline/omarchy-profile-20261203/dump.1.txt \
  --action pause=pipeline/omarchy-profile-20261203/dump.2.txt \
  --action move=pipeline/omarchy-profile-20261203/dump.3.txt \
  --action interact=pipeline/omarchy-profile-20261203/dump.4.txt \
  --action attack=pipeline/omarchy-profile-20261203/dump.5.txt \
  --json /tmp/efbb-name2/symbols_diff.json --csv /tmp/efbb-name2/symbols_diff.csv

python3 tools/function_names/shortlist.py --diff /tmp/efbb-name2/symbols_diff.json --limit 60
```

The second command prints the table. `--out <path>` writes it instead of stdout and refuses
any path under `pipeline/`, so the dumps and the committed `symbols_diff.{json,csv}` cannot be
overwritten from the tool. `--min-window attack` restricts it to one window.

Signals per function, all from `src/recomp/gen` and all printed as columns: `insn` (from the
header comment), `call` (RECOMP_ABI_CALL sites), `kn` (distinct call targets that are already in
`known_symbols.csv`), `icall` (RECOMP_ICALL_SAFE_AT sites), `slot` (distinct virtual-slot
offsets feeding those indirect calls), `data` (distinct immediates inside the guest data image,
0x00400000-0x00600000, which is where the property and error strings live), `fp` (float and x87
instructions), `br` (conditional branches). Each is scored by `w*log2(1+value)`; the body term
peaks at 250 instructions and turns negative past it, because a body that large usually spans
several subsystems and resists one honest name. A body of six instructions or fewer with no
calls and no data reference takes a flat penalty, and each extra action window costs three
points.

The ranking is worth reading with care: the top of it is the biggest vtable handlers in the set,
and all of those were rejected below. The useful rows start where the string and slot columns are
populated and the body is still small enough to follow — `0x001BD060`, rank 10 on the run this
pass used, is the first one that named cleanly. Adding rows to `known_symbols.csv` shifts the
`kn` column and therefore the order, so treat the numbers as a reading order, not a result.

## Counts

60 review rows were opened at `src/recomp/gen` (10 accepted, 50 rejected). Seven got a full or
near-full body read, twenty-four a substantial middle section, and the remaining twenty-nine the
entry block plus the immediate and call tables — enough to place each in one of the three reject
categories but not to name it. Two more bodies, `0x00178C20` and `0x001B50E0`, were read while
ranking and rejected for the same mixed-subsystem reason; they are not counted in the 60.

| | |
|---|---|
| reviewed | 60 |
| accepted | 10 |
| rejected | 50 |
| full or near-full body read | 7 |
| middle section read | 24 |
| entry block only | 29 |

Every accepted row cites the lines that carry the name: the string walk and per-character button
creation in `0x001BD060`, the curve sampling in `0x001AFEB0`, the template copy and error raise in
`0x003CBD00`, the `RGN` split in `0x001BBEB0`, the child walk in `0x00195980`, the clamped extent
maths in `0x0018C250`, the three property writes in `0x001A82E0`, the `player`/`none` lookup in
`0x00157F20`, the `CMSound_Codec_%s` format and registry lookup in `0x003D9990`, and the
`GUI_TRIANGLE` resolve in `0x0005EA70`.

No name rests on the button that isolated it. Where the action agrees with the code it is noted
in the CSV; where it does not, the name follows the code.

## Ten strongest additions

`0x001BD060 gui_text_input_button_map_build` — copies the three-row
`ABCDEFGHIJKLMNOPQRSTUVWXYZ\nabcdefghijklmnopqrstuvwxyz\n0123456789_` table to the stack, walks
it skipping `#` and newline, and creates one `CMWnd_CubeButton` per character with ID `KEY_%c`;
the `CELLROW`, `DEPTHROW`, `LOOKUP` and `CREATE_TEXT_INPUT_BUTTON_MAP` properties around it are
the layout.

`0x001AFEB0 keyframe_track_sample` — advances the track time at `+0x7E18` and samples an ordered
run of keyframe curves through `0x001AC4B0`, writing each result to `+0x7E20..+0x7E5C` and two
threshold booleans at `+0x7E38`/`+0x7E39`; the same function decrements a refcount at `+0x7E1C`
and returns early. This is the caller pass 1 counted 19 times.

`0x003CBD00 script_error_bad_expression` — copies the `Bad expression '` template from `0x5161DC`,
appends the offending script text and the line tail, and raises it; the same body also raises
"Can't use strings in numerical expressions.".

`0x001BBEB0 gui_element_rgn_parse` — reads the `RGN` property from an element, splits it on `,`
and scales each token to a number, storing the list into the caller's array.

`0x00195980 gui_child_window_find_by_class` — walks a window's children through virtual slots
`+0x38` and `+0x44` and compares each child's `CLASSNAME` against `CMWnd_` plus the requested
name.

`0x003D9990 sound_codec_create_by_name` — formats `CMSound_Codec_%s` and resolves it through the
class registry behind `0x557AA4`; the codec object it returns carries the vtable at `0x516888`.

`0x0018C250 object_box_extent_compute` — subtracts the three float pairs at `+0x1748/+0x174C`,
`+0x1750/+0x1754`, `+0x1758/+0x175C`, clamps each delta to `[0x518EF8, 0x51900C]`, scales by
`0x519030` and passes the packed extent to virtual slot `+0x480`. It reads the same fields the
pass-1 setters `0x0018C390`/`0x0018C3F0` write.

`0x001A82E0 gui_headings_text_config` — fetches a `GUI\CubeWnd` element and sets `TEXT`,
`HEADINGS` and `MINIFONT2` on it in that order.

`0x00157F20 player_entity_resolve` — resolves `player` through the registry object at `0x53AB44`,
falls back to `none`, and returns the entity through virtual slot `+0xCC`.

`0x0005EA70 gui_triangle_draw` — takes the four rect bounds from its argument block, resolves
`GUI_TRIANGLE` through virtual slot `+0x4C` and emits the triangle through `0x001A0FA0` and
`0x001A1210` with the per-corner colour masks.

## Rejects

**Too large, mixes subsystems (18).** `0x000C1070`, `0x000A5730`, `0x001A9330`, `0x000ABAD0`,
`0x00184A10`, `0x001B01D0`, `0x001949E0`, `0x003CE800`, `0x003C9E80`, `0x002307D0`, `0x00332430`,
`0x003CD850`, `0x003D6C40`, `0x003DF4C0`, `0x003EE360`, `0x002FE510`, `0x0003BC10`, `0x001BD810`.
These are the top of the shortlist and the honest answer is that no single name fits: `0x000C1070`
alone reaches movement strings, twenty virtual slots and 371 call sites. `0x001949E0` is the one
near miss — it parses the whole `CMWnd_` window property table (`CLASSNAME`, `ALIGNX0_LEFT`,
`COLOR_BG`, `RGNABS`, `SCRIPT_CREATE`), and a third pass with a window-specific vocabulary could
split it rather than name it.

**Generic vtable dispatch, nothing distinguishing (29).** `0x00031770`, `0x000B6800`,
`0x000B6DD0`, `0x000B78E0`, `0x001BE860`, `0x001AF820`, `0x001B2160`, `0x001FED60`, `0x00161300`,
`0x001AFC80`, `0x003B7FB0`, `0x00157970`, `0x001B1450`, `0x0008DF30`, `0x0020A450`, `0x001874D0`,
`0x001C7410`, `0x001AA020`, `0x00158370`, `0x001DCFD0`, `0x001DEAF0`, `0x00188A40`, `0x0016A090`,
`0x001B2920`, `0x00161630`, `0x00405270`, `0x001808B0`, `0x0015A550`, `0x0017D030`. Each is a
handler whose opening block differs only in which slots it touches and which struct fields it
copies; the numbers that would name them (which slot is what, what `+0x80C8` means) are not in the
generated C. `0x001B2920` is the closest: it and the pass-1 `0x001B2640 gui_mouse_anim_bounds`
read the same `+0x8070` halfword table, but the second name would be a guess about the cursor.

**Opaque block, caller-defined meaning (3).** `0x000351D0` builds an identity matrix and copies
0x40 bytes into a caller-supplied object, `0x003F1B10` compares and copies an opaque 44-byte key,
and `0x0049F6A5` sits in the DirectSound block at an unaligned entry, the same group pass 1 left
for the mixer's own symbol table.

## What remains for a third pass

The reject lists are the work queue, and none of it needs a new capture:

1. **Window vocabulary.** `gui_` names keep recurring (`0x001949E0`, `0x001BE860`, `0x001BBEB0`,
   `0x00195980`), so the widget property table itself is the missing reference. Extracting the
   `CMWnd_` class name and property strings from the XBE into a small table would let a pass name
   the property handlers by the property they apply instead of guessing.
2. **Slot map.** The `slot` column already clusters handlers by virtual offset. Resolving the
   offsets that belong to one class in the vtable data would turn "touches +0x9C, +0xDC" into a
   role, which is what the 29 generic-dispatch rejects need.
3. **Counts, still.** Nothing here ranks by how often a function ran, because the profiler is a
   presence bitmap. A `uint32_t` tally per VA would separate the handlers that matter from the
   ones that ran once.
4. **The script compiler.** `0x003CE800`, `0x003C9E80` and `0x003CD850` are one recursive-descent
   parser around `0x003CC410 script_parse_number` and `0x003CC080 script_parse_escape`. Naming
   them needs a walk of their call graph, not another profiler window.

## Table change

`tools/function_names/known_symbols.csv` gains 10 rows in the existing seven-column layout, 49
symbol rows in all. No existing row was edited. `tools/function_names/shortlist.py` is new and
reads only; it writes nothing unless `--out` names a path outside `pipeline/`.

Re-running the parser after the additions still reports 548 pause, 442 move, 449 interact and 818
attack rows (16, 11, 8 and 13 seeded). The CSV parses as 50 rows of exactly 7 fields with no
duplicate VAs and no duplicate names.
