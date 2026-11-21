#!/usr/bin/env bash
# Confirm the GLES backend is using the Apple GPU.
#
# This does not need Wayland or a gameplay session. It does need the Asahi
# render node. The Codex bubblewrap sandbox replaces /dev and does not
# dev-bind /dev/dri, so Mesa reports llvmpipe there.
set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
if [[ ! -x build/EscapeFromButcherBay ]]; then
    printf 'The release build is required.\n' >&2
    exit 2
fi

node=/dev/dri/renderD128
if [[ ! -c $node || ! -r $node || ! -w $node ]]; then
    printf 'No usable Asahi render node at %s.\n' "$node" >&2
    printf 'The Codex Linux sandbox hides /dev/dri, so this probe would report llvmpipe.\n' >&2
    printf 'Run it from a process that can open the host render node.\n' >&2
    exit 2
fi

if ! python3 - <<'PY'
import socket
import sys

try:
    pair = socket.socketpair()
except OSError as error:
    sys.exit(
        f"socketpair failed: {error}. This process cannot open Unix sockets, "
        "so the Wayland gameplay benchmark cannot run here."
    )
for endpoint in pair:
    endpoint.close()
PY
then
    exit 2
fi

probe=$(./build/EscapeFromButcherBay --probe-gpu 2>&1) || {
    printf '%s\n' "$probe" >&2
    exit 1
}
printf '%s\n' "$probe"
if [[ $probe != *"[NV2A GL] offscreen renderer: Apple "* ]]; then
    printf 'The render node is open, but the GLES renderer is not Apple.\n' >&2
    exit 1
fi
printf 'PASS: Apple GPU\n'
