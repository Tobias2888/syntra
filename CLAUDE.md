# SYNTRA: instructions for Claude sessions

Read `docs/PLAN.md` first. It is the source of truth. Two sessions work in parallel:
- **Session A ("Engine & Core")** owns `src/model, engine, hosting, fx, io, cli, mcp`, CMake, CI, packaging scripts.
- **Session B ("UI, Instruments & Content")** owns `src/ui, instruments, notation, content, app`, `resources/`, `content/manifest.json`, content scripts.

## Protocol (short version of PLAN §4)
- Start of every task: `git fetch && git rebase origin/main`, `gh issue list --label for-<A|B>`, read `docs/status/A.md` and `docs/status/B.md`.
- Work on branches `a/<topic>` / `b/<topic>`. There is no CI (the only GitHub workflow builds
  release packages, started by hand, without tests): before merging, build and run the full
  `ctest` locally, and the `rtsan` preset's tests when audio-thread code changed. Then open a PR, say in its body what was
  run, and merge it with `gh pr merge <pr> --squash --delete-branch`. Never push to `main` directly.
- The repo is public: commit with your GitHub noreply email (`git config user.email <id>+<login>@users.noreply.github.com`).
- Contract files (`src/model/**`, `src/engine/EngineFacade.h`, `src/engine/ProcessorRegistry.h`, `src/mcp/ToolRegistry.h`, `docs/CONTRACT.md`) change only in small PRs labelled `contract`.
- Need something from the other session? Open an issue labelled `for-A` or `for-B` (add `blocked` if waiting).
- After each merged PR, update your own `docs/status/<A|B>.md`.
- Only touch the other session's folders for trivial compile fixes, and say so in the PR body.

## Real-time rules (audio thread)
No allocation, no locks, no file/network I/O, no logging inside `processBlock` or anything it calls. Mark such functions `[[clang::nonblocking]]` where possible; check with the `rtsan` preset.

## Conventions
- C++20, namespace `syntra`, PPQ = 960 ticks, parameters normalized 0..1 in the model.
- Parameter IDs of built-in processors are permanent: never rename, only add.
- Every change to what a saved or exported file contains needs a new version class, and old ones are never edited:
  see `docs/FILE_FORMATS.md`.
- Project files: `.snt`. Never commit samples or plugin binaries (they go to `content/cache/`, gitignored).
- clang-format before committing. Tests with Catch2; every PR adds or updates tests.

## Build
Arch packages: see docs/PLAN.md §6. Dependencies (JUCE 9, Catch2, ...) are downloaded by CPM into `.cache/cpm` on first configure.

```bash
cmake --preset debug          # or: release, ci (Release, no debug info, used for packages), rtsan (clang >= 20)
cmake --build --preset debug
ctest --preset debug          # all tests, on all cores
./build/debug/src/syntra_artefacts/Debug/SYNTRA          # the app
./build/debug/src/syntra-cli_artefacts/Debug/syntra-cli  # headless tool
```
(Release preset is RelWithDebInfo: paths contain `RelWithDebInfo` instead of `Debug`.)

## Targets and where code goes
- `syntra-juce`: all JUCE modules, compiled once. Never link `juce::juce_*` module targets anywhere else.
- `syntra-core` (A): model, engine, hosting, fx, io, mcp. `syntra-ui` (B): ui, instruments, notation, content.
- `syntra` (GUI app, `src/app`, B), `syntra-cli` (A), `syntra-tests` (Catch2, `tests/<module>/`).
- Add new .cpp files to `src/CMakeLists.txt` in your own target's list; add tests to `tests/CMakeLists.txt`.
- Built-in processors: subclass `syntra::BuiltinProcessor` (`src/engine/BuiltinProcessor.h`), register via
  `registerBuiltin` from an explicit register function (B: `registerInstrumentBuiltins()` in `src/instruments/`),
  which `src/app/Main.cpp` calls at startup next to `registerCoreBuiltins()`.
- UI development without audio: `createFakeEngine (project.getState())`.
- Real-time code: mark audio-thread functions with `SYNTRA_NONBLOCKING` (from BuiltinProcessor.h).

## Verifying with MCP (both sessions)
- Run the app with *Settings → General → MCP* turned on (or `syntra-cli serve-mcp --port 47911 --token t --settings /tmp/s.settings`) and talk to it through
  `syntra-mcp` (stdio) or HTTP. `tests/mcp/test_mcp.py` shows complete examples.
- Session B registers UI tools (`screenshot`, `show_panel`, `select_pattern`) via `mcp::registerTool` and installs a
  `mcp::UiBridge`; keep the `mcp::Host` implementation in `src/app/Main.cpp` working when restructuring the app.
- Settings file: Linux `~/.config/SYNTRA/SYNTRA.settings` (MCP port/token, audio device, recent files).
