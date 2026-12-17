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
Every package contains the General MIDI SoundFont FluidR3_GM (MIT, ~148 MB) for the ready-made instruments, staged by
`scripts/stage_sounds.py` (downloaded and checksum-verified through `scripts/fetch_content.py`, licence included). The
Windows and macOS packages also contain FFmpeg 9.1 (GPLv3, separate program, licence and source links in
`packaging/ffmpeg/`) for MP3/M4A export, fetched and checksum-verified by `scripts/fetch_ffmpeg.py`; Linux uses the
system's ffmpeg (optional dependency of the Arch package). Not bundled yet: third-party plugins and other sample content.
