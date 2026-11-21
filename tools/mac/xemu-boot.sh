#!/bin/bash
# Launch the game in xemu with this Mac's firmware and the disc image.
#
# Firmware lives in ~/Library/Application Support/xemu/xemu:
#   mcpx_1.0.bin      the boot ROM, from Ian's own archive on the NAS
#   Complex_4627.bin  a 1 MB retail BIOS image (xbox-4817), same archive
#   xbox_hdd.qcow2    an 8 GB qcow2, created with qemu-img
#
# What is missing for a playable boot: the console's dashboard. A retail BIOS
# with no dash on the HDD stops at the service screen, and xemu cannot boot a
# disc on its own. Put a dashboard image on the HDD (or use a prebuilt,
# formatted HDD) and this script will boot straight to the game.
set -u

XEMU="${XEMU:-/Applications/xemu.app/Contents/MacOS/xemu}"
ISO="${ISO:-/Volumes/nas/roms/xbox/Chronicles of Riddick, The - Escape from Butcher Bay (USA).xiso.iso}"
FOLDER="${FOLDER:-/Users/ian/projects/escape-from-butcher-bay/game_files}"

[ -x "$XEMU" ] || { echo "xemu not found at $XEMU" >&2; exit 1; }

# Prefer the extracted folder (no unpacking on every launch); fall back to the ISO.
if [ "${USE_ISO:-0}" = "1" ]; then
    DISC="$ISO"
else
    DISC="$FOLDER"
fi

# Settings that matter on an M4 Max, for the record. Set them once in
# Settings (they persist in xemu.toml); the command line cannot express them:
#   Display > Renderer          Vulkan        (Metal underneath; OpenGL is the slow path here)
#   Display > Resolution Scale  2x            (4x is available; 2x keeps 60 fps with headroom)
#   Display > VSync             on
#   System > Memory             64 MB
#   Audio > Backend             CoreAudio
exec "$XEMU" -dvd_path "$DISC" "$@"
