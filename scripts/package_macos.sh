#!/usr/bin/env bash
# Builds SYNTRA-<version>-macos.dmg (unsigned) from a Release build.
# Usage: scripts/package_macos.sh <build-dir> <out-dir> <version> [<sounds-dir>] [<ffmpeg-dir>]
# <ffmpeg-dir>: output of scripts/fetch_ffmpeg.py macos; shipped in SYNTRA.app/Contents/Resources (MP3/M4A export).
# <sounds-dir>: output of scripts/stage_sounds.py; shipped in SYNTRA.app/Contents/Resources/Instruments.
set -euo pipefail
build=$(cd "$1" && pwd)
mkdir -p "$2"
out=$(cd "$2" && pwd)
version=$3
sounds=${4:-}
ffmpeg=${5:-}
root=$(cd "$(dirname "$0")/.." && pwd)
config=Release

stage="$out/dmg-stage"
rm -rf "$stage" && mkdir -p "$stage/Command line tools"
cp -R "$build/src/syntra_artefacts/$config/SYNTRA.app" "$stage/"
if [ -n "$sounds" ]; then
    mkdir -p "$stage/SYNTRA.app/Contents/Resources/Instruments"
    cp "$sounds"/* "$stage/SYNTRA.app/Contents/Resources/Instruments/"
fi
for tool in syntra-cli syntra-mcp syntra-scanner; do
    cp "$build/src/$tool""_artefacts/$config/$tool" "$stage/Command line tools/"
done
cp "$root/packaging/macos/README-macOS.txt" "$stage/README.txt"
cp "$root/LICENSE" "$stage/LICENSE.txt"
cp "$root/docs/licenses/THIRD_PARTY.md" "$stage/"
ln -s /Applications "$stage/Applications"
if [ -n "$ffmpeg" ]; then
    resources="$stage/SYNTRA.app/Contents/Resources"
    mkdir -p "$resources/ffmpeg-license"
    cp "$ffmpeg/ffmpeg" "$resources/"
    cp "$ffmpeg/COPYING-GPLv3.txt" "$ffmpeg/README-ffmpeg.txt" "$resources/ffmpeg-license/"
    codesign --force --sign - "$resources/ffmpeg" || true
fi
# ad-hoc signature: required on Apple Silicon, not a Developer ID (Gatekeeper still warns, see README)
codesign --force --deep --sign - "$stage/SYNTRA.app" || true

dmg="$out/SYNTRA-$version-macos.dmg"
rm -f "$dmg"
hdiutil create -volname "SYNTRA $version" -srcfolder "$stage" -ov -format UDZO "$dmg"
rm -rf "$stage"
ls -l "$dmg"
