FFmpeg (bundled with SYNTRA for MP3 and M4A export)
====================================================

SYNTRA starts this ffmpeg program to encode MP3 and M4A (AAC) files. It is a separate program, not part of SYNTRA's
code, and is distributed under the GNU General Public License version 3 (see COPYING-GPLv3.txt next to this file).

Version: FFmpeg 9.1
 - Windows: "essentials" build by Gyan Doshi, https://www.gyan.dev/ffmpeg/builds/
   (archive: https://github.com/GyanD/codexffmpeg/releases/download/9.1/ffmpeg-9.1-essentials_build.zip)
 - macOS:   build by Martin Riedl, https://ffmpeg.martin-riedl.de/
   (archive: https://ffmpeg.martin-riedl.de/download/macos/amd64/1795212433_9.1/ffmpeg.zip,
    build configuration: https://ffmpeg.martin-riedl.de/download/macos/amd64/1795212433_9.1/versions.txt)

Source code of FFmpeg 9.1: https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz (https://github.com/FFmpeg/FFmpeg).
The source of the libraries these builds include is listed on the builders' pages above. If any of these links stop
working, ask at https://github.com/Tobias2888/syntra/issues and we will send you the source.

To use a different ffmpeg, set the environment variable SYNTRA_FFMPEG to its path.
