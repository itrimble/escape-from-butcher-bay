#!/bin/bash
# Assemble Escape from Butcher Bay.app from the files in this directory.
# The built arm64 binary is embedded, so the packaged app runs the build it
# was packaged with. Installs into /Applications when that is writable, and
# into ~/Applications otherwise.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
NAME="Escape from Butcher Bay.app"

# The binary to embed: an explicit EFBB_BIN wins, else the working build tree,
# else the copy the project keeps beside the sources.
BIN="${EFBB_BIN:-}"
if [ -z "$BIN" ]; then
    for c in "/tmp/efbb-mac-build/EscapeFromButcherBay" \
             "$ROOT/build/EscapeFromButcherBay.macos"; do
        if [ -x "$c" ]; then BIN="$c"; break; fi
    done
fi
[ -n "$BIN" ] && [ -x "$BIN" ] || {
    echo "No binary to package. Build first, or set EFBB_BIN." >&2
    exit 1
}

STAGE="$(mktemp -d /tmp/butcher-bay-app.XXXXXX)"
trap 'rm -rf "$STAGE"' EXIT
APP="$STAGE/$NAME"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$HERE/Info.plist" "$APP/Contents/Info.plist"
cp "$HERE/AppIcon.icns" "$APP/Contents/Resources/AppIcon.icns"
cp "$BIN" "$APP/Contents/MacOS/EscapeFromButcherBay"
chmod +x "$APP/Contents/MacOS/EscapeFromButcherBay"
xattr -cr "$APP" || true
codesign --force --sign - "$APP"
codesign --verify --strict "$APP"
echo "packaged $(basename "$BIN") ($(du -h "$BIN" | cut -f1)) into $NAME"

install_one() {
    local dest="$1"
    mkdir -p "$(dirname "$dest")" 2>/dev/null || return 1
    [ -w "$(dirname "$dest")" ] || return 1
    rm -rf "$dest"
    ditto "$APP" "$dest"
    # SMB copies pick up resource forks and the signature dies. Keep the
    # signed bundle only where codesign still verifies.
    if ! codesign --verify --strict "$dest" 2>/dev/null; then
        rm -rf "$dest"
        echo "removed $dest (signature did not survive the copy)"
        return 1
    fi
    /System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$dest" 2>/dev/null || true
    echo "installed $dest"
    return 0
}

install_one "/Applications/$NAME" || install_one "$HOME/Applications/$NAME" || {
    echo "Could not install into /Applications or ~/Applications." >&2
    exit 1
}

# The NAS project cannot keep a signature (resource forks on the share); it is
# opt-in because the copy is only useful as an archive.
if [ "${EFBB_INSTALL_NAS:-0}" = "1" ] && [ -d /Volumes/nas/projects/escape-from-butcher-bay ]; then
    install_one "/Volumes/nas/projects/escape-from-butcher-bay/$NAME" || true
fi
