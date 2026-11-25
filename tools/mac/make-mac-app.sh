#!/bin/bash
# Assemble a self-contained Escape from Butcher Bay.app bundle embedding the
# built arm64 Mach-O binary AND all required third-party Homebrew dylibs inside
# Contents/Frameworks/ (rewritten to @executable_path/../Frameworks/ and
# @loader_path/ and deep ad-hoc code signed). Installs into /Applications when
# writable, and ~/Applications otherwise.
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
FW="$APP/Contents/Frameworks"
EXE="$APP/Contents/MacOS/EscapeFromButcherBay"

mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$FW"
cp "$HERE/Info.plist" "$APP/Contents/Info.plist"
cp "$HERE/AppIcon.icns" "$APP/Contents/Resources/AppIcon.icns"
cp "$BIN" "$EXE"
chmod 755 "$EXE"

# Collect every non-system dylib referenced by the executable (plus sdl2-compat's
# runtime dlopen target libSDL3.dylib) into Contents/Frameworks/.
bundle_dylib() {
    local src="$1"
    local base="$2"
    local dst="$FW/$base"
    local dep=""
    local dep_base=""
    if [ ! -f "$dst" ]; then
        cp -L "$src" "$dst"
        chmod 755 "$dst"
        install_name_tool -id "@loader_path/$base" "$dst"
        # Rewrite any nested non-system dependencies inside this dylib.
        while IFS= read -r dep; do
            [ -n "$dep" ] || continue
            case "$dep" in
                /System/*|/usr/lib/*|@*) continue ;;
            esac
            if [ -f "$dep" ]; then
                dep_base="$(basename "$dep")"
                bundle_dylib "$dep" "$dep_base"
                install_name_tool -change "$dep" "@loader_path/$dep_base" "$dst"
            fi
        done < <(otool -L "$dst" | tail -n +2 | awk '{print $1}')
    fi
}

while IFS= read -r dep; do
    [ -n "$dep" ] || continue
    case "$dep" in
        /System/*|/usr/lib/*|@*) continue ;;
    esac
    if [ -f "$dep" ]; then
        base="$(basename "$dep")"
        bundle_dylib "$dep" "$base"
        install_name_tool -change "$dep" "@executable_path/../Frameworks/$base" "$EXE"
    fi
done < <(otool -L "$EXE" | tail -n +2 | awk '{print $1}')

# sdl2-compat dynamically dlopens libSDL3.dylib beside itself via @loader_path.
if [ -f "$FW/libSDL2-2.0.0.dylib" ]; then
    SDL3_SRC=""
    for cand in "/opt/homebrew/opt/sdl3/lib/libSDL3.0.dylib" \
                "/opt/homebrew/lib/libSDL3.0.dylib" \
                "/usr/local/opt/sdl3/lib/libSDL3.0.dylib"; do
        if [ -f "$cand" ]; then SDL3_SRC="$cand"; break; fi
    done
    if [ -n "$SDL3_SRC" ]; then
        bundle_dylib "$SDL3_SRC" "libSDL3.0.dylib"
        ln -sf "libSDL3.0.dylib" "$FW/libSDL3.dylib"
    fi
fi

# Verify zero remaining Homebrew / Cellar references in the bundle.
if otool -L "$EXE" "$FW"/*.dylib | grep -E '/opt/homebrew|/usr/local/Cellar' >&2; then
    echo "ERROR: non-bundled Homebrew dylib reference remained in $NAME" >&2
    exit 1
fi

xattr -cr "$APP" || true
# Ad-hoc sign embedded dylibs first, then deep-sign the application bundle.
for dylib in "$FW"/*.dylib; do
    [ -f "$dylib" ] && [ ! -L "$dylib" ] || continue
    codesign --force --sign - "$dylib"
done
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"
echo "packaged self-contained $(basename "$BIN") ($(du -sh "$APP" | cut -f1)) into $NAME"

install_one() {
    local dest="$1"
    mkdir -p "$(dirname "$dest")" 2>/dev/null || return 1
    [ -w "$(dirname "$dest")" ] || return 1
    rm -rf "$dest"
    ditto "$APP" "$dest"
    # SMB copies pick up resource forks and the signature dies. Keep the
    # signed bundle only where codesign still verifies.
    if ! codesign --verify --deep --strict "$dest" 2>/dev/null; then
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
