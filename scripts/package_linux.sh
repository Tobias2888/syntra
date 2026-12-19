#!/usr/bin/env bash
# Builds SYNTRA-<version>-x86_64.AppImage, SYNTRA-<version>-linux-x86_64.tar.gz, syntra_<version>_amd64.deb and
# syntra-bin-<version>-1-x86_64.pkg.tar.zst (Arch) from a Release build.
# Usage: scripts/package_linux.sh <build-dir> <out-dir> <version> [<sounds-dir>]
# <sounds-dir>: output of scripts/stage_sounds.py; shipped in usr/share/syntra/Instruments.
# Needs dpkg-deb, zstd (bsdtar optional, for the Arch .MTREE) and linuxdeploy (downloaded into <out-dir>/tools if
# missing). Session A.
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

# shared by the .deb and the Arch package: same files as the tar.gz, under /usr
pkgroot="$out/pkgroot"
installed_size() { du -sk --apparent-size "$1" | cut -f1; }   # KiB

# Debian/Ubuntu package (dpkg file triggers update the desktop, MIME and icon caches)
debname="syntra_${version}_amd64"
rm -rf "$pkgroot" && mkdir -p "$pkgroot/DEBIAN"
cp -r "$appdir/usr" "$pkgroot/" && chmod -R go-w "$pkgroot"
cat > "$pkgroot/DEBIAN/control" <<EOF
Package: syntra
Version: $version
Architecture: amd64
Maintainer: SYNTRA contributors <https://github.com/Tobias2888/syntra/issues>
Installed-Size: $(installed_size "$pkgroot/usr")
Depends: libasound2t64 | libasound2, libfreetype6, libfontconfig1, libx11-6, libxext6, libxinerama1, libxrandr2, libxcursor1, libxi6, libxcomposite1, libgl1, libcurl4t64 | libcurl4, hicolor-icon-theme, shared-mime-info
Recommends: ffmpeg
Suggests: jackd | pipewire-jack
Section: sound
Priority: optional
Homepage: https://github.com/Tobias2888/syntra
Description: pattern-based digital audio workstation
 SYNTRA has a channel rack, patterns, playlist, mixer and piano roll, and a
 built-in MCP server so AI assistants can work with the running app.
EOF
dpkg-deb --root-owner-group -Zxz --build "$pkgroot" "$out/$debname.deb"

# Arch package, the same content as the PKGBUILD from packaging/arch builds (install: pacman -U <file>)
archname="syntra-bin-$version-1-x86_64.pkg.tar.zst"
rm -rf "$pkgroot" && mkdir -p "$pkgroot"
cp -r "$appdir/usr" "$pkgroot/" && chmod -R go-w "$pkgroot"
mkdir -m755 "$pkgroot/usr/share/licenses"
mv "$pkgroot/usr/share/doc/syntra" "$pkgroot/usr/share/licenses/syntra-bin"
rmdir "$pkgroot/usr/share/doc"
{
    echo "pkgname = syntra-bin"
    echo "pkgbase = syntra-bin"
    echo "pkgver = $version-1"
    echo "pkgdesc = SYNTRA: pattern-based digital audio workstation with piano roll, mixer and an MCP server"
    echo "url = https://github.com/Tobias2888/syntra"
    echo "builddate = $(date +%s)"
    echo "packager = SYNTRA contributors"
    echo "size = $(( $(installed_size "$pkgroot/usr") * 1024 ))"
    echo "arch = x86_64"
    echo "license = AGPL-3.0-only"
    echo "provides = syntra"
    echo "conflicts = syntra"
    for d in alsa-lib freetype2 fontconfig libx11 libxext libxinerama libxrandr libxcursor libxi libxcomposite \
             libglvnd curl hicolor-icon-theme shared-mime-info; do
        echo "depend = $d"
    done
    echo "optdepend = jack: JACK audio (or pipewire-jack)"
    echo "optdepend = ffmpeg: MP3 and M4A export"
} > "$pkgroot/.PKGINFO"
chmod 644 "$pkgroot/.PKGINFO"
meta=(.PKGINFO)
if command -v bsdtar > /dev/null; then   # .MTREE lets `pacman -Qkk` check the files; pacman installs without it
    (cd "$pkgroot" && LANG=C bsdtar -czf .MTREE --uid 0 --gid 0 --format=mtree \
        --options='!all,use-set,type,uid,gid,mode,time,size,md5,sha256,link' .PKGINFO usr)
    meta+=(.MTREE)
else
    echo "bsdtar not found: $archname has no .MTREE" >&2
fi
(cd "$pkgroot" && tar --owner=0 --group=0 --numeric-owner --sort=name -cf - "${meta[@]}" usr) \
    | zstd -q -19 -T0 -f -o "$out/$archname"
rm -rf "$pkgroot"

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
ls -l "$out"/SYNTRA-"$version"* "$out/$debname.deb" "$out/$archname"
