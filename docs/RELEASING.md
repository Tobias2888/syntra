# Releasing SYNTRA

1. Set the version in `CMakeLists.txt` (`project(SYNTRA VERSION x.y.z ...)`) and merge that.
2. Tag main and push the tag: `git tag vX.Y.Z && git push origin vX.Y.Z`.
3. `.github/workflows/release.yml` builds and publishes a GitHub release with:
   - `SYNTRA-X.Y.Z-x86_64.AppImage` (Linux, built on Ubuntu 22.04 so it runs on older distros too)
   - `SYNTRA-X.Y.Z-linux-x86_64.tar.gz` and `PKGBUILD` (Arch: download the PKGBUILD, `makepkg -si`)
   - `SYNTRA-X.Y.Z-windows-x64-setup.exe` (Inno Setup, English/German, `.snt` file association) and a `.zip`
   - `SYNTRA-X.Y.Z-macos.dmg` (unsigned; the README inside explains how to open it past Gatekeeper)
   - `SHA256SUMS.txt`
4. A manual run (Actions → Release → Run workflow) builds the same packages as artifacts without publishing.

Scripts: `scripts/package_linux.sh`, `scripts/package_windows.ps1`, `scripts/package_macos.sh`; files in `packaging/`.
Not bundled yet: third-party plugins and sample content (Session B's content manifest), ffmpeg (MP3/M4A export uses a
system ffmpeg or one placed next to the program).
