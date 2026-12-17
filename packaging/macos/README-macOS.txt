SYNTRA for macOS
================

1. Drag SYNTRA.app into the Applications folder.
2. SYNTRA is not signed by Apple. The first time, open it with a right click (or Control-click) on
   SYNTRA.app -> Open -> Open. If macOS still refuses: System Settings -> Privacy & Security ->
   "Open Anyway", or in Terminal:  xattr -dr com.apple.quarantine /Applications/SYNTRA.app
3. The command line tools (syntra-cli, syntra-mcp) are in the "Command line tools" folder. Copy them
   to /usr/local/bin if you want to use them from a terminal (e.g. for AI clients: syntra-mcp).
4. This is an Intel build. Macs with Apple Silicon run it through Rosetta, which macOS offers to install
   on the first start. Plugins then need an Intel (or universal) version too.
5. MP3 and M4A export work out of the box in the app (ffmpeg is included). syntra-cli needs its own:
   brew install ffmpeg

SYNTRA is free software under the GNU AGPL v3 (see LICENSE.txt). Source code:
https://github.com/Tobias2888/syntra
