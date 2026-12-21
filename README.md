# SYNTRA

An FL Studio–style digital audio workstation (channel rack, patterns, playlist, mixer, piano roll) for Linux, Windows and macOS, with a built-in MCP server so AI assistants can work with the running app.

Status: early development. Each pattern is written either in the piano roll or as sheet music. Songs can be exported as sheet music (PDF). See [docs/PLAN.md](docs/PLAN.md) for the full plan and [docs/status/](docs/status/) for progress.

## Download

Get the newest version from the [releases page](https://github.com/Tobias2888/syntra/releases):

- **Linux**: the `.AppImage` (make it executable, then start it), on Debian/Ubuntu the `.deb`
  (`sudo apt install ./syntra_*_amd64.deb`), on Arch the `.pkg.tar.zst` (`sudo pacman -U syntra-bin-*.pkg.tar.zst`) or the
  `PKGBUILD` (`makepkg -si` in its folder). MP3 and M4A export need `ffmpeg` from your package manager.
- **Windows**: the `-setup.exe`. It is not signed, so SmartScreen warns: "More info", then "Run anyway".
- **macOS**: the `.dmg` (Intel build, runs through Rosetta on Apple Silicon). It is not signed by Apple; the README
  inside explains how to open it.

## Connect an AI assistant (MCP)

Turn on MCP in *Settings → General → MCP*. While SYNTRA is running it then offers an MCP server on
`http://127.0.0.1:47800/mcp` (local only, protected by a token).
The easiest way to connect Claude Code is the bridge program, which reads the token from SYNTRA's settings:

```bash
claude mcp add syntra -- /path/to/syntra-mcp
```

The AI can then read and edit the open project (channels, patterns, notes, playlist, tempo), control playback,
render audio and get loudness numbers back. Every AI change is one undo step named "AI: ...".
Without a window (for scripts and tests): `syntra-cli serve-mcp`.

License: AGPL-3.0-or-later (see [LICENSE](LICENSE)).
