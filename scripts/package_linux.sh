#!/usr/bin/env bash
# Builds SYNTRA-<version>-x86_64.AppImage and SYNTRA-<version>-linux-x86_64.tar.gz from a Release build.
# Usage: scripts/package_linux.sh <build-dir> <out-dir> <version> [<sounds-dir>]
# <sounds-dir>: output of scripts/stage_sounds.py; shipped in usr/share/syntra/Instruments.
# Needs linuxdeploy (downloaded into <out-dir>/tools if missing). Session A.
set -euo pipefail

build=$(realpath "$1")
out=$(realpath -m "$2")
version=$3
sounds=${4:-}
root=$(cd "$(dirname "$0")/.." && pwd)
config=Release

bin_app="$build/src/syntra_artefacts/$config/SYNTRA"
bin_cli="$build/src/syntra-cli_artefacts/$config/syntra-cli"
bin_mcp="$build/src/syntra-mcp_artefacts/$config/syntra-mcp"
bin_scan="$build/src/syntra-scanner_artefacts/$config/syntra-scanner"
for f in "$bin_app" "$bin_cli" "$bin_mcp" "$bin_scan"; do
    [ -x "$f" ] || { echo "missing $f (build the ci or release preset first)" >&2; exit 1; }
done

mkdir -p "$out" "$out/tools"
appdir="$out/AppDir"
rm -rf "$appdir"
mkdir -p "$appdir/usr/bin" "$appdir/usr/share/applications" "$appdir/usr/share/icons/hicolor/scalable/apps" \
         "$appdir/usr/share/mime/packages" "$appdir/usr/share/doc/syntra"
install -m755 "$bin_app" "$bin_cli" "$bin_mcp" "$bin_scan" "$appdir/usr/bin/"
install -m644 "$root/packaging/linux/syntra.desktop" "$appdir/usr/share/applications/syntra.desktop"
install -m644 "$root/packaging/linux/syntra.svg" "$appdir/usr/share/icons/hicolor/scalable/apps/syntra.svg"
install -m644 "$root/packaging/linux/syntra-mime.xml" "$appdir/usr/share/mime/packages/syntra.xml"
install -m644 "$root/LICENSE" "$appdir/usr/share/doc/syntra/LICENSE"
[ -f "$root/docs/licenses/THIRD_PARTY.md" ] && install -m644 "$root/docs/licenses/THIRD_PARTY.md" "$appdir/usr/share/doc/syntra/"
if [ -n "$sounds" ]; then
    mkdir -p "$appdir/usr/share/syntra/Instruments"
    install -m644 "$sounds"/* "$appdir/usr/share/syntra/Instruments/"
fi

# plain archive (for the Arch package and anyone who wants no AppImage)
tarname="SYNTRA-$version-linux-x86_64"
rm -rf "$out/$tarname" && mkdir -p "$out/$tarname"
cp -r "$appdir/usr/." "$out/$tarname/"
tar -C "$out" -czf "$out/$tarname.tar.gz" "$tarname"
rm -rf "$out/$tarname"

linuxdeploy="$out/tools/linuxdeploy-x86_64.AppImage"
if [ ! -x "$linuxdeploy" ]; then
    curl -fsSL -o "$linuxdeploy" \
        https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
    chmod +x "$linuxdeploy"
fi

# ALSA, JACK and the X/GL libraries come from the system: bundling them breaks audio and graphics on other distros
(cd "$out" && APPIMAGE_EXTRACT_AND_RUN=1 OUTPUT="SYNTRA-$version-x86_64.AppImage" VERSION="$version" "$linuxdeploy" \
    --appdir "$appdir" \
    --executable "$appdir/usr/bin/SYNTRA" \
    --desktop-file "$appdir/usr/share/applications/syntra.desktop" \
    --icon-file "$appdir/usr/share/icons/hicolor/scalable/apps/syntra.svg" \
    --exclude-library 'libasound.so*' --exclude-library 'libjack.so*' --exclude-library 'libGL*' \
    --output appimage)
rm -rf "$appdir"
ls -l "$out"/SYNTRA-"$version"*
