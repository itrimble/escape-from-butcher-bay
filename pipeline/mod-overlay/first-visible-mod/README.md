# First visible mod: a font swap through the overlay

The overlay redirects a read-only guest open to a file in a mod folder. This is the first change
that is visible in the game rather than only in a log.

## Recipe

The overlay key is the guest path after the drive, case-folded. For `D:\Content\Fonts\Text.xfc`
the key is `content/fonts/text.xfc`, so the mod folder mirrors the disc layout:

```sh
mkdir -p /tmp/mod-font/content/fonts
for f in game_files/Content/Fonts/*; do
    b=$(basename "$f" | tr '[:upper:]' '[:lower:]')
    cp game_files/Content/Fonts/Palatino.xfc "/tmp/mod-font/content/fonts/$b"
done
RECOMP_MOD_OVERLAY=/tmp/mod-font ./build-overlay/EscapeFromButcherBay
```

Substituting Palatino for every font makes the change unmistakable. No game file is modified;
`game_files/` stays untouched and the overlay directory holds only copies.

## Evidence

Both captured at 75 s on omarchy, title screen, same binary (`481545a` + the POSIX hook fix):

| capture | what it shows |
|---|---|
| `menu-base-font.png` | "Press START" in the original blocky sans face |
| `menu-overlay-palatino.png` | the same string in serif Palatino |

The text region differs in 35,128 of 85,400 pixels (41%). Six font files were opened from the
overlay in that run, including `Z:\FileCache\Content\Fonts\Text.xfc`, which is the cache-shadowing
case: the title reads the font from the cache, and the mod copy wins.

Log lines from that run:

```
[OVERLAY] D:\Content\FONTS\TEXT.XFC -> /tmp/mod-font/content/fonts/text.xfc
[OVERLAY] D:\Content\Fonts\HeadingS.xfc -> /tmp/mod-font/content/fonts/headings.xfc
[OVERLAY] Z:\FileCache\Content\Fonts\Text.xfc -> /tmp/mod-font/content/fonts/text.xfc
```

No faults, window presented, and no stray processes afterwards.

The font files themselves are game content and are not committed; only these crops and the recipe.
