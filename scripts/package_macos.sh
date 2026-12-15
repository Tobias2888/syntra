#!/usr/bin/env bash
# Builds SYNTRA-<version>-macos.dmg (unsigned) from a Release build. Usage: scripts/package_macos.sh <build-dir> <out-dir> <version>
set -euo pipefail
build=$(cd "$1" && pwd)
mkdir -p "$2"
out=$(cd "$2" && pwd)
version=$3
root=$(cd "$(dirname "$0")/.." && pwd)
config=Release

stage="$out/dmg-stage"
rm -rf "$stage" && mkdir -p "$stage/Command line tools"
cp -R "$build/src/syntra_artefacts/$config/SYNTRA.app" "$stage/"
for tool in syntra-cli syntra-mcp syntra-scanner; do
    cp "$build/src/$tool""_artefacts/$config/$tool" "$stage/Command line tools/"
done
cp "$root/packaging/macos/README-macOS.txt" "$stage/README.txt"
cp "$root/LICENSE" "$stage/LICENSE.txt"
ln -s /Applications "$stage/Applications"
# ad-hoc signature: required on Apple Silicon, not a Developer ID (Gatekeeper still warns, see README)
codesign --force --deep --sign - "$stage/SYNTRA.app" || true

dmg="$out/SYNTRA-$version-macos.dmg"
rm -f "$dmg"
hdiutil create -volname "SYNTRA $version" -srcfolder "$stage" -ov -format UDZO "$dmg"
rm -rf "$stage"
ls -l "$dmg"
