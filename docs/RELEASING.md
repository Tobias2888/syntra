# Releasing SYNTRA

1. Set the version in `CMakeLists.txt` (`project(SYNTRA VERSION x.y.z ...)`) and merge that.
2. On GitHub open *Actions > Release > Run workflow*. It builds the packages for Linux, Windows and macOS on GitHub's machines and
   runs no tests, so run them locally first. Nothing starts it automatically. Without "draft" the packages are only attached to
   the run, to try them out. With "draft" they also end up in a draft release `vX.Y.Z` that only people with write access see.
   The address for crash reports comes from the repository variable `SYNTRA_CRASH_REPORT_URL`
   (*Settings > Secrets and variables > Actions > Variables*): the address that SYNTRA's app page in
   [Crashdesk](https://github.com/Tobias2888/crashdesk) shows, `https://<server>/v1/apps/<app key>/crash`. Without it no
   crash reports are sent.
3. Download the `symbols-*` files of the run and keep them (GitHub deletes them after 90 days): crash reports only contain
   addresses, which need exactly these files (see "Reading a crash" below).
4. Try the packages, then publish the draft. That also creates the tag.

## Building the packages by hand
Each on its own operating system, same steps everywhere:
   ```bash
   python scripts/stage_sounds.py sounds
   python scripts/fetch_ffmpeg.py windows ffmpeg      # or macos; not needed on Linux
   cmake --preset ci -DSYNTRA_CRASH_REPORT_URL=https://<server>/v1/apps/<app key>/crash   # without it none are sent
   cmake --build --preset ci --target syntra syntra-cli syntra-mcp syntra-scanner
   ```
   - Linux: `scripts/package_linux.sh build/ci dist X.Y.Z sounds` makes `SYNTRA-X.Y.Z-x86_64.AppImage`,
     `SYNTRA-X.Y.Z-linux-x86_64.tar.gz`, `syntra_X.Y.Z_amd64.deb` (Debian/Ubuntu) and
     `syntra-bin-X.Y.Z-1-x86_64.pkg.tar.zst` (Arch, `pacman -U`). Needs `dpkg-deb` and `zstd`; with `bsdtar` installed
     the Arch package also gets a `.MTREE`. The AppImage and the .deb only run on systems with the same or a newer glibc
     than the build machine, so build on an old distro (Ubuntu 22.04 with g++-12) for a public release.
     For Arch, fill in `@VERSION@` and `@SHA256@` (of the tar.gz) in `packaging/arch/PKGBUILD.in` and save it as `PKGBUILD`.
   - Windows (MSVC prompt, Inno Setup 6 installed):
     `scripts\package_windows.ps1 -Build build\ci -Out dist -Version X.Y.Z -Sounds sounds -Ffmpeg ffmpeg` makes
     `SYNTRA-X.Y.Z-windows-x64-setup.exe` (English/German, `.snt` file association) and a `.zip`.
   - macOS: `scripts/package_macos.sh build/ci dist X.Y.Z sounds ffmpeg` makes `SYNTRA-X.Y.Z-macos.dmg` (unsigned; the
     README inside explains how to open it past Gatekeeper).
   Every release contains the AppImage, tar.gz, `.deb`, `.pkg.tar.zst`, `PKGBUILD`, Windows `-setup.exe` and `.zip`, macOS `.dmg`
   and `SHA256SUMS.txt`.

Scripts: `scripts/package_linux.sh`, `scripts/package_windows.ps1`, `scripts/package_macos.sh`; files in `packaging/`.
Every package contains the General MIDI SoundFont FluidR3_GM (MIT, ~148 MB) for the ready-made instruments, staged by
`scripts/stage_sounds.py` (downloaded and checksum-verified through `scripts/fetch_content.py`, licence included). The
Windows and macOS packages also contain FFmpeg 9.1 (GPLv3, separate program, licence and source links in
`packaging/ffmpeg/`) for MP3/M4A export, fetched and checksum-verified by `scripts/fetch_ffmpeg.py`; Linux uses the
system's ffmpeg (optional dependency of the Arch package). Not bundled yet: third-party plugins and other sample content.

## Crash reports
They go to [Crashdesk](https://github.com/Tobias2888/crashdesk), a server of its own (the one in `server/crash-reports`
was replaced by it). Its app page for SYNTRA shows the crashes grouped into problems; the marker of the app is `SYNTRA`.
Builds made for the old server post to `/v1/crash`: set `LEGACY_CRASH_APP=syntra` on Crashdesk so that their reports
still arrive. Old reports are imported with `crashdesk import-reports <old reports folder> --app syntra`.

### Reading a crash
Frames look like `SYNTRA(+0x12ab)`. With the unstripped program of exactly that release (the `symbols-*` files):
`addr2line -Cfpie SYNTRA 0x12ab`.
