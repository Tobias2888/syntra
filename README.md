# SYNTRA

An FL Studio–style digital audio workstation (channel rack, patterns, playlist, mixer, piano roll, sheet-music mode) for Linux, Windows and macOS, with a built-in MCP server so AI assistants can work with the running app.

Status: early development. See [docs/PLAN.md](docs/PLAN.md) for the full plan and [docs/status/](docs/status/) for progress.

## Connect an AI assistant (MCP)

While SYNTRA is running it offers an MCP server on `http://127.0.0.1:47800/mcp` (local only, protected by a token).
The easiest way to connect Claude Code is the bridge program, which reads the token from SYNTRA's settings:

```bash
claude mcp add syntra -- /path/to/syntra-mcp
```

The AI can then read and edit the open project (channels, patterns, notes, playlist, tempo), control playback,
render audio and get loudness numbers back. Every AI change is one undo step named "AI: ...".
Without a window (for scripts and tests): `syntra-cli serve-mcp`.

License: AGPL-3.0-or-later (see [LICENSE](LICENSE)).
