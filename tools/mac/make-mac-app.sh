#!/bin/bash
# Assemble Escape from Butcher Bay.app from the files in this directory.
# Installs a local copy in ~/Applications and one beside the project.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
NAME="Escape from Butcher Bay.app"
STAGE="$(mktemp -d /tmp/butcher-bay-app.XXXXXX)"
APP="$STAGE/$NAME"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$HERE/Info.plist" "$APP/Contents/Info.plist"
cp "$HERE/AppIcon.icns" "$APP/Contents/Resources/AppIcon.icns"
cp "$HERE/launch" "$APP/Contents/MacOS/launch"
chmod +x "$APP/Contents/MacOS/launch"
xattr -cr "$APP" || true
codesign --force --sign - "$APP"
codesign --verify --strict "$APP"

install_one() {
    local dest="$1"
    mkdir -p "$(dirname "$dest")"
    rm -rf "$dest"
    ditto "$APP" "$dest"
    # SMB copies pick up resource forks and the signature dies. Keep the
    # signed bundle only where codesign still verifies.
    if ! codesign --verify --strict "$dest" 2>/dev/null; then
        rm -rf "$dest"
        echo "removed $dest (signature did not survive the copy)"
        return 0
    fi
    echo "installed $dest"
}

install_one "$HOME/Applications/$NAME"
if [ -d /Volumes/nas/projects/escape-from-butcher-bay ]; then
    install_one "/Volumes/nas/projects/escape-from-butcher-bay/$NAME"
fi
rm -rf "$STAGE"
