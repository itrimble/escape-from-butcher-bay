#!/bin/sh
# Refresh the widescreen proof used by the release post from a real game run.
# This is the "capture the footage" half of the content stage; the promotion
# clips are rendered from these same frames by build_content.sh.
set -eu

root=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
post=${1:?usage: capture_evidence.sh <post.md>}
post_dir=$(dirname "$post")
app=${EFBB_BIN:-$root/build-ci/EscapeFromButcherBay}
[ -x "$app" ] || { echo "capture: missing game binary $app" >&2; exit 2; }

run=""
before=""
after=""
for attempt in 1 2; do
    run=$(mktemp -d "${TMPDIR:-/tmp}/efbb-content.XXXXXX")
    mods="$run/mods"
    mkdir -p "$mods"
    ln -s "$root/mods/widescreen-16x10" "$mods/widescreen-16x10"
    toggle="$run/ws-on"
    : > "$toggle"

    EFBB_BIN="$app" python3 "$root/tools/mac/capture_frames.py" "content-$(date +%s)" \
        --drive courtyard --ws-pair --ws-pair-press "" --settle 5 --ws-pair-wait 2.5 \
        --toggle-file "$toggle" -- \
        RECOMP_MODS_DIR="$mods" RECOMP_WS_TOGGLE="$toggle" RECOMP_WS_ASPECT=1.6 \
        2>&1 | tee "$run/capture.log"

    before=$(sed -n 's/^\[cap\] baseline: //p' "$run/capture.log" | tail -n 1)
    after=$(sed -n 's/^\[cap\] modded: //p' "$run/capture.log" | tail -n 1)
    base_frames=$(sed -n 's/^\[cap\] widescreen baseline frames: //p' "$run/capture.log" | tail -n 1)
    mod_frames=$(sed -n 's/^\[cap\] widescreen modded frames: //p' "$run/capture.log" | tail -n 1)
    if [ -f "$before" ] && [ -f "$after" ] && [ "${base_frames:-0}" -ge 5 ] && [ "${mod_frames:-0}" -ge 5 ]; then
        break
    fi
    echo "capture: attempt $attempt produced ${base_frames:-0}/${mod_frames:-0} frames; retrying" >&2
done
[ -f "$before" ] || { echo "capture: no baseline frame" >&2; exit 1; }
[ -f "$after" ] || { echo "capture: no modded frame" >&2; exit 1; }
[ "${base_frames:-0}" -ge 5 ] && [ "${mod_frames:-0}" -ge 5 ] || {
    echo "capture: too few frames after two attempts" >&2
    exit 1
}

python3 "$root/tools/mac/compose_ws_proof.py" \
    --before "$before" --after "$after" --outdir "$run/proof" --aspect 1.6

python3 - "$run/proof/metrics.json" "$post" <<'PY'
import json
import re
import sys

metrics = json.load(open(sys.argv[1]))
text = open(sys.argv[2]).read()
match = re.search(r"Widescreen diff = ([0-9.]+)%", text)
if not match:
    sys.exit("capture: the post has no 'Widescreen diff' stat to check")
claimed = float(match.group(1))
actual = float(metrics["changed_percent"])
if abs(claimed - actual) > 0.10:
    sys.exit(f"capture: post claims {claimed:.2f}% but the fresh pair is "
             f"{actual:.2f}%; update the post before rendering")
print(f"capture: fresh widescreen diff {actual:.2f}% matches the post ({sys.argv[1]})")
PY

cp "$run/proof/before.png" "$post_dir/assets/before-4x3.png"
cp "$run/proof/after.png" "$post_dir/assets/after-16x10.png"
cp "$run/proof/comparison.png" "$post_dir/assets/widescreen-comparison.png"

python3 - "$post_dir/capture.json" "$before" "$after" "$run/proof/metrics.json" <<'PY'
import json
import sys
from pathlib import Path

out, before, after, metrics = sys.argv[1:]
data = json.load(open(metrics))
Path(out).write_text(json.dumps({
    "before": before,
    "after": after,
    "changed_percent": data.get("changed_percent"),
    "hud": data.get("hud_probe"),
}, indent=2) + "\n")
PY

echo "capture: refreshed $post_dir/assets from $run"
